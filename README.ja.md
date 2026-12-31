<p align="right"><a href="README.md" lang="en">English</a> &nbsp;·&nbsp; <strong>日本語</strong></p>

<p align="center">
  <img src="resource/cat_walk.gif" width="160" alt="歩く猫のシルエット">
</p>

<h1 align="center">TaskbarNeko</h1>

<p align="center">
  <img src="TaskbarNeko-preview.gif" alt="Windows のタスクバーで動く TaskbarNeko の猫">
</p>

<p align="center">
  <strong>Windows のタスクバーに、小さな猫が一匹。</strong><br>
  CPU 使用率が上がるほど、足取りも速くなります。
</p>

<p align="center">
  <strong><a href="https://github.com/kidohide/TaskbarNeko/releases/download/v1.0/TaskbarNeko-v1.0-windows-x64.zip">v1.0 をダウンロード · Windows x64</a></strong> &nbsp;·&nbsp;
  <a href="#使い方">使い方</a> &nbsp;·&nbsp;
  <a href="#ビルド">ビルド</a>
</p>

## リリース v1.0

[**TaskbarNeko-v1.0-windows-x64.zip**](https://github.com/kidohide/TaskbarNeko/releases/download/v1.0/TaskbarNeko-v1.0-windows-x64.zip)  ·  [リリースノートと SHA-256](https://github.com/kidohide/TaskbarNeko/releases/tag/v1.0)

Windows x64 向けのポータブル版です。ZIP には `TaskbarNeko.exe` と英語・日本語の README が入っています。12 種類のアニメーションとアイコンはすべて EXE に内蔵しています。

## 使い方

ZIP を好きなフォルダーに展開し、**`TaskbarNeko.exe`** を起動してください。インストールは不要です。メイン画面のタスクバーに猫が現れます。

- **移動**　猫をタスクバーに沿ってドラッグします。透明な部分では下のタスクバーをクリックできます。
- **色の変更**　猫を右クリックして「黒猫」または「白猫」を選びます。暗いタスクバーには白猫がおすすめです。
- **自動起動**　右クリックで「Windows起動時に自動起動」を選ぶと、次回のサインインから自動で起動します。もう一度選ぶと解除できます。
- **バージョンの確認**　右クリックで「このプログラムについて」を選ぶと、バージョンと著作権情報を確認でき、GitHub のページも開けます。
- **終了**　猫を右クリックして「TaskbarNeko を終了」を選びます。

右クリックメニューは Windows の表示言語に合わせて、日本語環境では日本語、それ以外では英語で表示します。

同じ Windows セッションで起動できるのは 1 つだけです。すでに猫がいるときにもう一度起動しても、猫は増えません。

**全画面表示にすると**、メイン画面のタスクバーが隠れている間は、猫も隠れてひと休みします。タスクバーが戻ると、同じ位置とコマから再生を再開します。別のモニターだけで全画面表示にした場合は、そのまま動き続けます。

## CPU 使用率と猫の動き

CPU 使用率に応じて、猫の動きが変わります。今のアニメーションを 1 周してから次の動きに移ります。

| CPU 使用率 | 動き |
| --- | --- |
| 10% 未満 | ひと休み |
| 10% 以上 30% 未満 | 歩く |
| 30% 以上 50% 未満 | 早歩き |
| 50% 以上 80% 未満 | 走る |
| 80% 以上 100% 以下 | 全力疾走 |

休憩中のしぐさは、あくび、顔洗い、ふみふみなど 8 種類。直前と同じしぐさは続けず、次の動きをランダムに選びます。

<details>
<summary>アニメーション素材</summary>

移動には [resource](resource/) の `cat_walk.gif`、`cat_brisk_walk.gif`、`cat_run.gif`、`cat_sprint.gif` を使います。休憩中のしぐさを増やすには、[resource/cat_relax](resource/cat_relax/) に GIF を追加して再ビルドします。

</details>

## 表示位置と設定

自動起動は初期状態ではオフです。有効にすると、現在のユーザーのスタートアップフォルダーに、実行中の EXE を指す `TaskbarNeko.lnk` を作成します。EXE を移動した場合は、移動先で起動して自動起動を再設定してください。

タスクバーが横置きなら左右に、縦置きなら上下にドラッグできます。タスクバーの向きや長さが変わっても、猫の向きと相対位置を維持します。

<details>
<summary>表示サイズと全画面表示への切り替え</summary>

| タスクバーの位置 | 動画のサイズ | 配置 |
| --- | --- | --- |
| 上・下 | タスクバーの高さの 80% | 上下中央 |
| 左・右 | タスクバーの幅の 90% | 左右中央 |

元の GIF の余白を含めて縦横比を保ち、サイズを整数ピクセルに丸めます。アプリの切り替え時にタスクバーの表示状態を確認し、F11 や自動非表示による変化も約 1 秒ごとに確認します。ウィンドウを最大化しても、タスクバーが見えていれば猫は隠れません。

</details>

<details>
<summary>設定ファイルと初期値</summary>

初回起動時に `%LOCALAPPDATA%\TaskbarNeko\設定.ini` を作成します。色を選んだときと、ドラッグを終えたときに設定を保存し、次回起動時に復元します。

```ini
[TaskbarNeko]
Color=Black
Position=7200
```

- `Color` は黒猫が `Black`、白猫が `White` です。
- `Position` は左端または上端を `0`、右端または下端を `10000` とした位置です。初期値は移動できる範囲の 72% です。

手動で編集するときはアプリを終了し、UTF-8 で保存してください。値が欠けている場合や不正な場合は、その項目に初期値を使います。旧版のレジストリ設定は読み書きしません。

</details>

## ビルド

Visual Studio の **C++ によるデスクトップ開発**、Windows SDK、**Windows 用 C++ CMake ツール** をインストールします。プロジェクト直下で PowerShell を開き、次のコマンドを実行します。

```powershell
.\build.cmd
```

GIF を埋め込んだ x64 Release 版の **`dist\TaskbarNeko.exe`** だけが出力されます。

Visual Studio 2026 Community、MSVC x64、Windows SDK 10.0.26100.0 で動作を確認しています。

<details>
<summary>640 コマをひとつの実行ファイルに収める仕組み</summary>

- [PackGifs](tools/PackGifs.cpp) は Windows Imaging Component で 1200 × 660 の GIF を読み込み、各コマの位置、透過、描画後の復元方法を反映します。輝度を `0.299R + 0.587G + 0.114B` で計算し、128 未満を不透明、128 以上を透明にします。
- [Animation.h](src/Animation.h) は Lanczos-3 で高さ 128 px に縮小し、アルファ値を 8 ビットで保持します。x64 版は SSE2 で横方向を 4 行、縦方向を最大 16 列ずつ処理し、完全に透明な行のまとまりは計算を省きます。
- [MaskEncoder.h](tools/MaskEncoder.h) は透明と黒の連続部分をまとめ、周辺画素に応じた rANS で可逆圧縮します。全画素の復元をビルド時に検証し、表示時間とともに `cats.bin` として埋め込みます。
- [FrameCache.h](src/FrameCache.h) は初めて選ばれた動画を復号し、表示サイズの 32 ビット DIB に変換して再利用します。動画ごとに表示位置がずれないように幅をそろえ、白猫の輪郭には乗算済みアルファを使います。
- [TaskbarNeko.cpp](src/TaskbarNeko.cpp) は次のコマの表示時刻かウィンドウメッセージを待ちます。整数ミリ秒の一定間隔では周期タイマーを再利用し、予定から 1 ms 以上ずれた場合は補正します。`UpdateLayeredWindow` には毎回サイズと読み出し位置を指定します。

</details>

## 猫ができるまで

ページの上で歩いている猫は、アプリで実際に使っている `cat_walk.gif` です。

アニメーションとアプリアイコンの制作には ChatGPT と Codex を使いました。まず C++ で猫の動きの下絵を描き、各コマのポーズに合わせて家猫の画像を生成しました。そこから輪郭を抜き出し、動きが滑らかにつながるように整えています。

## ライセンス

Copyright (c) 2026 Hideyuki KIDO · [zlib License](LICENSE) · SPDX `Zlib`

商用を含め、利用・改変・再配布ができます。実行ファイル単体での配布も可能です。原作者を偽らず、ソースコードを配布するときはライセンス表示を変更せずに残し、改変した場合はその旨を明記してください。

コード、文書、猫のアニメーションやアプリアイコンを含む独自の素材には、作者が権利を持つ範囲でこのライセンスを適用します。
