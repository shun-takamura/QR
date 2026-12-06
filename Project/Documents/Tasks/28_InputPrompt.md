# 28. 操作表示の切り替え（最後に使った入力機器）

2026-12-06 作成。作業 0（エンジンの土台）。ビルド未確認。

UI の操作表示は「最後に入力があった機器」に合わせる（ユーザー決定）。
例：キーボードの SPACE でジャスト回避 → 派生 UI が出る → 途中でパッドを触ったら表示がパッドのボタンに変わる。

この API を使うチャット：
- 作業 2：操作表示の切り替え（ゲーム側の表示を置き換える）
- 作業 3：ボス登場ムービーのスキップ表示
- 作業 4：ジャスト回避の派生ボタン表示

## 1. API 一覧

ファイルはすべて `GameEngine/Core/Input/`。ゲーム側からは `InputManager::GetActionMap()` で `InputActionMap*` を取って呼ぶ。

### 型（`PhysicalBinding.h`）

| 型 | 中身 |
|---|---|
| `enum class InputDeviceKind { KeyboardMouse, Gamepad }` | 操作表示に使う機器のまとまり。割り当て用の `InputDevice`（Keyboard / Mouse / Gamepad）とは別 |
| `struct InputPromptLabel { std::string text; Vector4 color; bool hasColor; }` | 表示 1 つ分。`text` は UTF-8（割り当てが無ければ空）、`color` は色の無いボタン・キーなら白、`hasColor` はパッドの A/B/X/Y だけ true |

### 最後に使った機器（`InputActionMap`）

| 関数 | 中身 |
|---|---|
| `InputDeviceKind GetLastDevice() const` | 最後に入力があった機器。**UI はこれに合わせる**。パッドがつながっていない間は KeyboardMouse を返す |
| `bool IsLastDeviceChanged() const` | このフレームで `GetLastDevice()` の値が変わったか（パッドの抜き差しも含む）。表示を作り直すきっかけ用 |
| `void SetLastDevice(InputDeviceKind)` | 強制的に決める（オプション画面・デバッグ用） |
| `void UpdateLastDevice()` | 毎フレームの判定。`InputManager::Update()` と `ReplaySystem::AdvanceReplay()` が呼ぶので**ゲーム側からは呼ばない** |

### 表示する文字（`InputActionMap`）

| 関数 | 中身 |
|---|---|
| `std::string GetActionDisplayName(int actionId) const` | 最後に使った機器での表示名。**UI はふつうこれ** |
| `std::string GetActionDisplayName(int actionId, InputDeviceKind kind) const` | 機器を指定した表示名。スロット 0 → 1 の順に見て、`kind` に合う最初の割り当てを使う。無ければ空文字 |
| `InputPromptLabel GetActionPrompt(int actionId) const` | 最後に使った機器での表示名と色 |
| `InputPromptLabel GetActionPrompt(int actionId, InputDeviceKind kind) const` | 機器を指定した表示名と色 |

### 1 つの割り当て（`PhysicalBinding` の static）

| 関数 | 中身 |
|---|---|
| `static std::string GetDisplayName(const PhysicalBinding&)` | 表示名（表に無ければ空） |
| `static bool GetDisplayColor(const PhysicalBinding&, Vector4& outColor)` | ボタン固有の色（A/B/X/Y だけ true） |
| `static InputPromptLabel GetPromptLabel(const PhysicalBinding&)` | 上の 2 つをまとめたもの |
| `bool IsKind(InputDeviceKind) const` | この割り当てがその機器のまとまりに入るか |

### 呼び出し例（ゲーム側）

```cpp
InputActionMap* map = input->GetActionMap();

// 文字だけ
std::string label = map->GetActionDisplayName(static_cast<int>(Action::Dodge));
// キーボードを最後に触った → "SPACE"、パッドを触った → "A"

// 色つき（パッドの A/B/X/Y はボタンの色、それ以外は UI 側の色を使う）
InputPromptLabel prompt = map->GetActionPrompt(static_cast<int>(Action::Dodge));
Vector4 color = prompt.hasColor ? prompt.color : kMyUiTextColor;
textRenderer->DrawText(prompt.text, pos, scale, color);

// 機器が変わった時だけ作り直す
if (map->IsLastDeviceChanged()) {
	RebuildPrompts();
}
```

文字は直接書かない。割り当て（キーコンフィグ）から引くので、割り当てを変えれば表示も変わる。

## 2. 判定のしかた

`UpdateLastDevice()` は各デバイスの Update（リプレイ中は ApplyReplay）の後に毎フレーム呼ばれる。

| 機器 | 「使った」とみなす入力 |
|---|---|
| キーボード | どれかのキーを押した瞬間 |
| マウス | ボタンを押した瞬間 / ホイール / 移動（動き続けた量の合計が `kMouseMoveThreshold` = 24 カウントを超えたら。止まったフレームで合計を 0 に戻すので、小さな揺れでは切り替わらない） |
| パッド | ボタンを押した瞬間 / トリガーがデッドゾーンを超えた瞬間 / スティックがデッドゾーンの外に出た瞬間か、外で `kStickMoveThreshold` = 0.2 以上動いたとき（倒しっぱなしで止まっている間は理由にしない） |

- 同じフレームに両方の入力があったときは今の機器のまま
- 初期値は Gamepad（コンシューマー向けの方針）。ただしパッドがつながっていない間は `GetLastDevice()` が KeyboardMouse を返す
- しきい値は `InputAction.cpp` の無名名前空間の定数

## 3. 表示名の表（`PhysicalBinding.cpp` の `k*DisplayTable`）

保存用の名前の表（`kb.Space` など）とは別の表。大文字にそろえる。矢印はフォントに字が無いことがあるので英語で書く。

| 機器 | 表示名 |
|---|---|
| キーボード | `A`〜`Z` / `0`〜`9` / `F1`〜`F12` / `SPACE` `ENTER` `ESC` `BACKSPACE` `TAB` / `LSHIFT` `RSHIFT` `LCTRL` `RCTRL` `LALT` `RALT` / `UP` `DOWN` `LEFT` `RIGHT` / `,` `.` `/` `;` `'` `[` `]` `-` `=` |
| マウス | `LMB` `RMB` `MMB` `MB4` |
| パッド | `A` `B` `X` `Y` `LB` `RB` `LT` `RT` `VIEW`(Back) `MENU`(Start) `L3` `R3` `D-PAD UP` `D-PAD DOWN` `D-PAD LEFT` `D-PAD RIGHT` |

パッドの色（`kGamepadColorA/B/X/Y`）：A=緑・B=赤・X=青・Y=黄。

キーを増やすときは保存用の表（`kKeyboardTable`）と表示用の表（`kKeyboardDisplayTable`）の両方に足す。

## 4. 変更したファイル

- `GameEngine/Core/Input/PhysicalBinding.h/.cpp`（InputDeviceKind・InputPromptLabel・表示名と色）
- `GameEngine/Core/Input/InputAction.h/.cpp`（最後に使った機器・アクションの表示名）
- `GameEngine/Core/Input/InputManager.cpp`（Update の最後で UpdateLastDevice）
- `GameEngine/Core/ReplaySystem.cpp`（再生中も注入の後に UpdateLastDevice、1 か所）

新しいファイルは無し（vcxproj の変更なし）。ArcanaEngine への同期が必要。
