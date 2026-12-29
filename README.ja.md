# BT2USB HID

[English README](README.md)

Raspberry Pi Pico 2 W を使った Bluetooth 入力機器の USB 変換アダプタです。Bluetooth キーボードやマウスなどを PC の USB 入力機器として利用できます。

本プロジェクトは個人開発の実験的なファームウェアです。

## 主な機能

- Bluetooth Classic HID / BLE HOGP
- USB Boot HID キーボード・マウス（BIOS/UEFI での利用を想定）
- 複数のキーボード・マウスの同時接続と入力統合
- BOOTSEL ボタンでペアリング開始・キャンセル・登録全消去
- USB WebHID 設定アプリで登録機器の名前・種類アイコンの表示、個別解除、PIN 表示、ログ確認
- オプションの SSD1306 128×32 OLED
- Magic Mouse の縦横スクロール、Magic Trackpad の Windows 高精度タッチパッド
- 初代 SteelSeries Stratus の iAP2 入力を Windows XInput に変換（実験的）

## 必要なもの

- Raspberry Pi Pico 2 W
- USB データ通信対応ケーブル
- 必要に応じて SSD1306 128×32 I2C OLED（3.3 V）

| OLED | Pico 2 W |
|---|---|
| VCC | 3V3 OUT |
| GND | GND |
| SDA | GP4（物理ピン6） |
| SCL | GP5（物理ピン7） |

I2C アドレスは 0x3C です。OLED がなくても動作します。OLED を取り付けると、PC の設定アプリを開かずに以下の情報を確認できます。

- 現在の接続数とペアリング済み機器の登録数
- 接続中の機器の種類アイコン・名前・取得できた電池残量
- ペアリング中の状態と、キーボードのペアリングに必要な PIN

通常はコントラストを抑え、ペアリングや PIN 入力時には明るくなります。

## ビルドと書き込み

Pico SDK 2.3.1、Arm GNU Toolchain 15.2.Rel1、CMake、Ninja を使用します。VS Code の Raspberry Pi Pico 拡張機能からもビルドできます。

SDK を手動で準備する場合はサブモジュールを含めて取得し、PICO_SDK_PATH と PICO_TOOLCHAIN_PATH を設定します。

    git clone --branch 2.3.1 --recurse-submodules https://github.com/raspberrypi/pico-sdk.git
    cmake -S . -B build -G Ninja -DPICO_BOARD=pico2_w -DCMAKE_BUILD_TYPE=Release
    cmake --build build

1. BOOTSEL ボタンを押しながら Pico 2 W を PC に接続します。
2. マスストレージとして表示された RP2350 ドライブに build/bt2usbhid.uf2 をコピーします。
3. 再起動後、USB 入力機器として使用できます。

公開用の USB VID/PID と配布条件は [RELEASE.md](RELEASE.md) を参照してください。

通常ビルドでは WebUI に接続・ペアリングなど主要なログを最大64件保存します。詳細な診断が必要な場合は CMake の設定コマンドに `-DBT2USB_VERBOSE_LOGS=ON` を追加すると、詳細ログ（512件）を有効にできます。

## ペアリング

| BOOTSEL 操作 | 動作 |
|---|---|
| 短押し | ペアリング開始 |
| ペアリング中の短押し | ペアリングをキャンセル |
| 5秒以上押して離す | すべてのペアリング情報を削除し再起動 |

PIN を入力するキーボードは WebUI に表示されたコードを確認できます。登録枠は8台です。実際の同時接続可能台数は無線状態や機器によって異なります。

## 設定アプリ

プロジェクトのディレクトリで次のコマンドを実行します。

    python -m http.server 8000 --directory web

Chrome または Edge で [http://localhost:8000](http://localhost:8000) を開き、アダプタを接続します。設定は USB 経由で行われます。Wi-Fi は不要です。

## 電池残量

WebUIの登録機器一覧に電池残量を表示します。BLEの標準Battery Service、HIDのBattery Strengthレポート、Apple機器の0x47および0x90レポートに対応しています。接続後に取得し、使用中の機器は最短15分間隔で更新します。未操作の機器には定期取得を行わず、機器からの自発的な通知は即時反映します。BLE 接続では通常の通信間隔を維持しつつ、機器が未操作時に最大4回の接続イベントを省略できる設定にしています。取得失敗時は使用中に1時間後から再試行します。**Refresh battery levels** で手動更新もできます。旧型 Apple Wireless Keyboard の Feature Report は自動判定します。初期型Magic Mouse・Magic Trackpadも自動取得します。Classic HIDの取得要求がタイムアウトしたり機器が切断された場合、その機器の自動取得はアダプタ再起動まで停止します。取得できない場合は「—」を表示します。

## 検証状況

キーボード、マウス、初代 Magic Mouse・Magic Trackpad、OLED、WebHID および初代 Stratus を実機で確認しています。Stratus では Windows の XInput からボタン、左右スティック、アナログトリガーの入力を取得しています。接続完了前の操作による入力状態とボタン配置、自動再接続は追加検証が必要です。

新型 Apple 機器と BIOS/UEFI は幅広い実機検証が必要です。Wii リモコン、振動、ユーザーによるキー割り当て変更は未対応です。

## ライセンス

本プロジェクトの自作コードと文書は [MIT ライセンス](LICENSE) です。Pico SDK、BTstack、CYW43 ドライバ、TinyUSB、Mbed TLS などには個別のライセンスが適用されます。詳細は [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) を参照してください。

Apple、Raspberry Pi、Microsoft、SteelSeries、Nintendo 等の製品名は互換性の説明に使用しています。本プロジェクトは各社の公式製品・認証製品ではありません。
