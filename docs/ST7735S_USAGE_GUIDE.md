# Jetson Orin NXからST7735Sを使用するための実装解説

## 1. この資料について

この資料は、本リポジトリの `src/main.cpp`、`src/st7735s.cpp`、
`include/st7735s.hpp` がST7735S搭載TFT LCDをどのように制御しているかを
解説する。対象は主に80×160ピクセルの0.96インチモジュールである。

コマンド値、待ち時間、転送サイズなどは現在の実装を基準に記載している。
ST7735Sモジュールにはパネル、ガンマ、表示領域のオフセット、色順、反転極性が
異なる製品があるため、別製品では設定値の調整が必要になる。

## 2. ソフトウェア構成

プログラムはLinuxのユーザー空間で動作し、次の2つのインターフェースを使う。

| 用途 | Linuxインターフェース | 実装 |
|---|---|---|
| SCLK、MOSI、CS | `spidev` | `/dev/spidevX.Y` と `ioctl()` |
| D/C、RESET、BL | libgpiod | `/dev/gpiochipN` のライン |

ST7735Sからの読み出しは行わないため、MISOは使用しない。描画はRAM上の
RGB565フレームバッファへ行い、最後に画面全体をSPI転送する方式である。

処理の全体像は次のとおり。

```text
main()
  ├─ コマンドライン解析
  ├─ St7735s生成
  │    ├─ SPIデバイスを開く、Mode 0・8 bit・速度を設定
  │    ├─ D/C GPIOを出力として確保
  │    ├─ RESET GPIOを出力として確保
  │    └─ 必要ならBL GPIOを出力として確保
  ├─ initialize() : リセットとLCD初期化
  ├─ PPM読込み、またはテストパターン描画
  ├─ display() : RGB565フレーム全体をLCD GRAMへ転送
  ├─ Enter入力待ち
  └─ バックライトOFF、GPIOとSPIを解放
```

## 3. 配線と信号の役割

| LCD表記例 | 方向 | 役割 | Jetson側 |
|---|---:|---|---|
| VCC | 入力 | モジュール電源 | 3.3 V（製品仕様を確認） |
| GND | - | 基準電位 | GND |
| SCL / CLK | 入力 | SPIクロック | SPI SCLK |
| SDA / DIN | 入力 | SPIデータ | SPI MOSI |
| CS | 入力 | LCD選択、通常Low有効 | SPI CS |
| DC / A0 | 入力 | Low: コマンド、High: データ | 任意の出力GPIO |
| RES / RST | 入力 | ハードウェアリセット、Low有効 | 任意の出力GPIO |
| BL / LED | 入力 | バックライト制御 | 出力GPIOまたは3.3 V |

ロジック信号は3.3 V系で使用する。GPIOのコマンドライン値は物理ヘッダ番号では
なく、libgpiodのラインオフセットである。例えば `--dc 122` は
`gpiochip0` のライン122を意味する。

## 4. SPI信号と論理タイミング

### 4.1 SPI設定

`openSpi()` は次の条件を `ioctl()` で設定する。

- SPI Mode 0: CPOL=0、CPHA=0
- 1ワード8ビット
- MSB first（Linux spidevの標準設定）
- クロック: `--speed`、デフォルト8 MHz
- CS: 選択したspidevデバイスのハードウェアCS

Mode 0ではSCLKのアイドル状態はLowで、受信側は立ち上がりエッジでMOSIを
取り込む。1バイトはビット7からビット0の順に送信される。

```text
                 ┌───┐   ┌───┐           ┌───┐
SCLK  ───────────┘   └───┘   └── ... ───┘   └──────
                   ↑       ↑                 ↑
                 sampling edge (Mode 0)

MOSI  ──────────< D7 >< D6 >< ... >< D1 >< D0 >─────

CS    ────────────┐                         ┌─────────
                  └─────────────────────────┘
```

この図は論理関係を示すもので、セットアップ時間などのns単位の電気的規格は
使用するST7735Sモジュールのデータシートに従う。

### 4.2 コマンドとデータの区別

ST7735Sの4線SPIではD/C信号で同じMOSI上の値を区別する。

```text
コマンド送信: D/C=0 → SPIでコマンド1バイトを送信
データ送信  : D/C=1 → SPIでパラメータまたは画素データを送信
```

実装では `command()` がD/CをLowにし、`data()` がHighにしてから
`writeSpi()` を呼ぶ。例えばRGB565設定は次の順序になる。

```text
D/C=0  MOSI=0x3A  (COLMODコマンド)
D/C=1  MOSI=0x05  (16 bit/pixelを指定)
```

各 `SPI_IOC_MESSAGE(1)` の間ではハードウェアCSが一度解除される場合がある。
D/CはSPI転送中には変更されず、転送開始前に確定する。

### 4.3 転送サイズ

Linuxのspidevは1メッセージのバッファサイズが標準で4,096バイトであることが
多い。一方、80×160のRGB565画像は次のサイズになる。

```text
80 × 160 × 2 byte = 25,600 byte
```

`writeSpi()` はデータを最大4,096バイトに分割し、複数回の
`SPI_IOC_MESSAGE(1)` で送る。分割しない場合は環境によって
`SPI transfer failed: Message too long` (`EMSGSIZE`) になる。

理論上、1 MHzで25,600バイトを送る部分だけでも約205 msかかる。
8 MHzなら約25.6 msである。実際にはioctl、CS切替、GPIO操作などの時間が加わる。

## 5. リセットタイミング

`hardwareReset()` はRESETを次の順に操作する。

```text
RESET  ────────┐           ┌────────────────────────
               └───────────┘
        High 10 ms Low 20 ms       High 120 ms
```

その後、ソフトウェアリセットとSleep Outを実行する。

```text
ハードウェアリセット完了
  → SWRESET (0x01)
  → 150 ms待機
  → SLPOUT  (0x11)
  → 120 ms待機
```

これらはプログラムが明示的に確保している待ち時間である。別の初期化列へ変更する
場合も、リセット、Sleep Out、Display On前後の待ち時間を削除しないこと。

## 6. 初期化シーケンス

`initialize()` が送るコマンドを実行順に示す。

| 順番 | コマンド | 値 | 実装上の目的 |
|---:|---|---|---|
| 1 | SWRESET `0x01` | - | ソフトウェアリセット |
| 2 | SLPOUT `0x11` | - | スリープ解除 |
| 3 | FRMCTR1 `0xB1` | `01 2C 2D` | Normal modeのフレームレート設定 |
| 4 | FRMCTR2 `0xB2` | `01 2C 2D` | Idle modeのフレームレート設定 |
| 5 | FRMCTR3 `0xB3` | `01 2C 2D 01 2C 2D` | Partial modeのフレームレート設定 |
| 6 | INVCTR `0xB4` | `07` | 反転方式設定 |
| 7 | PWCTR1 `0xC0` | `A2 02 84` | 電源制御1 |
| 8 | PWCTR2 `0xC1` | `C5` | 電源制御2 |
| 9 | PWCTR3 `0xC2` | `0A 00` | 電源制御3 |
| 10 | PWCTR4 `0xC3` | `8A 2A` | 電源制御4 |
| 11 | PWCTR5 `0xC4` | `8A EE` | 電源制御5 |
| 12 | VMCTR1 `0xC5` | `0E` | VCOM設定 |
| 13 | INVOFF `0x20` | - | 初期化途中では反転OFF |
| 14 | MADCTL `0x36` | 設定から生成 | 走査方向、回転、RGB/BGR |
| 15 | COLMOD `0x3A` | `05` | RGB565、16 bit/pixel |
| 16 | GMCTRP1 `0xE0` | 16バイト | 正極性ガンマ設定 |
| 17 | GMCTRN1 `0xE1` | 16バイト | 負極性ガンマ設定 |
| 18 | NORON `0x13` | - | Normal display mode |
| 19 | INVON/INVOFF | `0x21` / `0x20` | `--invert` に従う |
| 20 | DISPON `0x29` | - | 表示ON |

実装中の待ち時間は、SWRESET後150 ms、SLPOUT後120 ms、NORON後10 ms、
DISPON後100 msである。最後にバックライトをONにする。

### 6.1 MADCTLと回転

`madctlValue()` はMY、MX、MV、BGRビットを組み立てる。

| `--rotation` | 設定する走査方向ビット |
|---:|---|
| 0 | MX + MY |
| 1 | MY + MV |
| 2 | なし |
| 3 | MX + MV |

デフォルトではBGRビットも設定する。`--rgb` を指定するとBGRビットを外す。
パネルによって見かけの回転方向や必要なオフセットが異なる。

### 6.2 表示反転

`--invert` は色データそのものを書き換えるオプションではなく、LCDへINVON
(`0x21`) を送る設定である。パネルの光学特性によっては、INVOFFでは赤・青や
緑の階調まで不自然に見える。本リポジトリで確認した80×160パネルは、
デフォルトBGRのまま `--invert` を指定すると正しい色になった。

## 7. 描画と画面転送

### 7.1 RGB565形式

フレームバッファの1画素は `uint16_t` のRGB565である。

```text
bit 15             bit 11 bit 10          bit 5 bit 4          bit 0
┌──────────────────────┬──────────────────────┬─────────────────────┐
│ Red: 5 bit           │ Green: 6 bit         │ Blue: 5 bit         │
└──────────────────────┴──────────────────────┴─────────────────────┘
```

`rgb565(r, g, b)` は8ビットRGBを `RRRRRGGGGGGBBBBB` に量子化する。
LCDへの送信時は16ビット値の上位バイト、下位バイトの順に送る。

例: 純粋な赤 `(255, 0, 0)` は `0xF800` となり、MOSIには `F8 00` の順で流れる。

### 7.2 アドレスウィンドウ

`setAddressWindow()` は、次のシーケンスで書込み範囲を指定する。

```text
CASET (0x2A)
  → X開始上位、X開始下位、X終了上位、X終了下位
RASET (0x2B)
  → Y開始上位、Y開始下位、Y終了上位、Y終了下位
RAMWR (0x2C)
  → 続くデータをGRAMへ書込み
```

LCDコントローラ内部のGRAMと実際の表示領域が一致しないモジュールがあるため、
送信前に `x_offset` と `y_offset` を加算する。デフォルトはX=26、Y=1である。

### 7.3 `display()` の処理

`display()` は現在の可視領域全体をアドレスウィンドウに設定し、フレームバッファを
上位バイト優先のバイト列へ変換して送信する。部分更新ではなく、呼出しごとに
常に全画面を転送する。

描画APIの役割は次のとおり。

| API | 処理 |
|---|---|
| `clear()` | フレームバッファ全体を単色で塗る |
| `drawPixel()` | 範囲内の1画素を更新 |
| `drawLine()` | Bresenham方式で直線を描画 |
| `drawRect()` / `fillRect()` | 矩形の輪郭／塗りつぶし |
| `drawCircle()` / `fillCircle()` | 円の輪郭／塗りつぶし |
| `drawChar()` / `drawText()` | 内蔵5×7 ASCIIフォントを描画 |
| `loadPpm()` | P6 PPM画像をRGB565へ変換して格納 |

これらの関数だけではLCDへ転送されない。最後に `display()` を呼ぶ必要がある。

## 8. `main.cpp` の処理

`main()` はまず引数を `DisplayConfig` へ反映する。D/CとRESETは必須で、負の値や
未指定の場合はエラーになる。次に `St7735s` オブジェクトを作り、SPIとGPIOを
確保して初期化する。

`--image` がある場合はP6形式のPPMを読み込む。画像の幅と高さはパネル設定と
完全に一致し、最大値は255でなければならない。画像指定がなければ色帯、文字、
矩形、円からなるテストパターンをフレームバッファへ描画する。

画面転送後はEnter入力を待つ。この間LCDへの再転送は行わない。Enterが押されると
バックライトを消灯し、デストラクタがGPIOラインとSPIファイルを解放する。
例外は `Error: ...` と標準エラーへ表示され、終了コード1を返す。

## 9. コマンドラインオプション

| オプション | 必須 | デフォルト | 説明 |
|---|---:|---|---|
| `--spi PATH` | - | `/dev/spidev0.0` | 使用するSPIデバイス |
| `--chip NAME` | - | `gpiochip0` | libgpiodのGPIOチップ名 |
| `--dc N` | 必須 | - | D/CのGPIOラインオフセット |
| `--reset N` | 必須 | - | RESETのGPIOラインオフセット |
| `--backlight N` | - | 未使用 | BLのGPIOラインオフセット |
| `--width N` | - | 80 | 可視領域の幅 |
| `--height N` | - | 160 | 可視領域の高さ |
| `--x-offset N` | - | 26 | GRAM内のX開始オフセット |
| `--y-offset N` | - | 1 | GRAM内のY開始オフセット |
| `--rotation 0..3` | - | 0 | MADCTLによる回転 |
| `--speed HZ` | - | 8000000 | SPIクロック周波数 |
| `--rgb` | - | BGR | MADCTLのBGRビットを外す |
| `--invert` | - | 反転OFF | INVONを有効にする |
| `--image FILE.ppm` | - | テスト画像 | 指定したP6 PPMを表示 |

## 10. ビルドと基本的な使い方

### 10.1 ビルド

```bash
sudo apt update
sudo apt install -y build-essential cmake pkg-config libgpiod-dev gpiod python3-pil

cmake -S . -B build
cmake --build build -j
```

### 10.2 GPIOの確認

```bash
gpioinfo gpiochip0
```

物理ピン番号をそのまま `--dc` や `--reset` に指定しない。Jetsonのpinmuxと
デバイスツリーでGPIO出力として利用可能になっていることも確認する。

### 10.3 テストパターン表示

この環境で確認した設定例は次のとおり。

```bash
sudo ./build/st7735s_demo \
  --spi /dev/spidev0.0 \
  --chip gpiochip0 \
  --dc 122 \
  --reset 126 \
  --speed 1000000 \
  --invert
```

安定動作を確認後、配線品質とモジュール仕様に合わせてSPI速度を上げる。

### 10.4 JPEG/PNGの表示

付属ツールで画像をパネルと同じサイズのバイナリP6 PPMへ変換する。

```bash
python3 tools/image_to_ppm.py images/milford.jpg images/milford.ppm \
  --width 80 --height 160
```

表示する。

```bash
sudo ./build/st7735s_demo \
  --spi /dev/spidev0.0 \
  --dc 122 \
  --reset 126 \
  --speed 1000000 \
  --invert \
  --image images/milford.ppm
```

## 11. ライブラリとして使う例

別のC++プログラムから使用する場合の最小例を示す。

```cpp
#include "st7735s.hpp"

int main() {
  DisplayConfig config;
  config.width = 80;
  config.height = 160;
  config.x_offset = 26;
  config.y_offset = 1;
  config.spi_speed_hz = 1000000;
  config.bgr = true;
  config.invert = true;

  St7735s lcd("/dev/spidev0.0", "gpiochip0", 122, 126, -1, config);
  lcd.initialize();
  lcd.clear(St7735s::rgb565(0, 0, 0));
  lcd.drawText(4, 4, "HELLO", St7735s::rgb565(255, 255, 255),
               St7735s::rgb565(0, 0, 0), 1);
  lcd.display();
}
```

BLを3.3 Vへ直結している場合、コンストラクタのbacklight offsetには `-1` を
渡す。GPIOで制御する場合は該当ラインオフセットを指定する。

## 12. トラブルシューティング

### `SPI transfer failed: Message too long`

SPIメッセージがspidevのバッファ上限を超えている。現在の `writeSpi()` は
4,096バイトに分割するため、修正後に再ビルドする。

```bash
cmake --build build -j
```

### 青と赤が入れ替わる

`--rgb` の有無を切り替える。これはMADCTLのBGRビットを変更する。

### 青が赤く、緑の階調も不自然

`--invert` を試す。確認済みの80×160パネルでは `--rgb` は付けず、
`--invert` のみで正常な色になった。

### 画像がずれる、切れる

`--x-offset` と `--y-offset` を調整する。128×160パネルなら次も試す。

```bash
--width 128 --height 160 --x-offset 0 --y-offset 0
```

### 画面が不安定、表示が崩れる

SPI速度を1 MHzまで下げ、GND、SCLK、MOSI、CS、D/Cの配線を短くして確認する。

```bash
--speed 1000000
```

### `dmesg` に通常の転送ログがない

このプログラムはユーザー空間からspidevを使うため、正常なSPI転送は通常
`dmesg` に出ない。プログラム自身の `Error: ...` と終了コードを確認する。

```bash
echo $?
```

`0` は正常終了、`1` は例外による失敗を表す。必要に応じて
`sudo dmesg --level=err,warn` でカーネル側の警告を確認する。

## 13. 実装上の注意点

- この実装は書込み専用で、LCD IDやステータスの読出しはしない。
- `display()` は常に全画面更新であり、差分更新や部分転送は実装していない。
- 80×160ではフレームバッファが25,600バイト、送信用バイト列も25,600バイト必要になる。
- `display()` の変換中は一時的にフレームバッファと送信用配列の両方を保持する。
- BLをGPIO制御する場合、終了時に消灯する。3.3 V直結の場合はソフトウェアで消灯できない。
- TFTはバックライトを消してもGRAM内容を保持するが、電源を切れば表示は失われる。
- 初期化の電源、VCOM、ガンマ値はパネル依存であり、別モジュールではデータシートや販売元の初期化例に合わせて変更する。

