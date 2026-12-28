Title: STOVE 用プラグイン
Author: 合資会社ワムソフト 渡邊剛

●これは何？

STOVE ストア (PC) 対応用のプラグインです。
STOVE PC SDK 3.5 以降の新 API (BaseSDK.dll / Stove_* 系) を使います。

SDK 3.x は 64bit 版しか提供されていないため、このプラグインも 64bit 専用です。

●ファイルとコンパイルについて

STOVE PC SDK は同梱していません。STOVE の開発者向けサイトから入手し、
環境変数 STOVE_PCSDK に SDK のフォルダ (Include / lib / dll がある所) を設定してください。
SDK 3.6.0 で動作を確認しています。

  cmake -S . -B build -A x64
  cmake --build build --config Release

readme.txt			このファイル
manual.tjs			プラグイン追加メソッド類の説明
resource.rc			AppKey / GameId の既定値 (ダミー)

●使い方

manual.tjs 参照

・実行ファイルと同じ場所に SDK の dll/x64/BaseSDK.dll を置いてください。
・AppKey と GameId は、DLL の文字列リソース (1: AppKey, 3: GameId) を書き換えて
  埋め込むか、Stove.init() の引数で渡します。
  ※実際のキーを resource.rc に書いたままコミットしないよう注意してください。

●SDK 2.x 版からの変更点

・SecretKey は不要になりました。
・初期化の前にランチャからの起動かどうかの確認が入ります。ランチャ経由でなければ
  SDK がゲームを起動し直すので、init のコールバックに STOVE_PC_INIT_RESTART が
  来たらすぐに終了してください。
・requestUser の結果から memberNo が無くなり、userId が入ります。
  requestOwnership / requestStat / requestRank の結果からも memberNo が無くなりました。
・requestRank の pageIndex は 1 起点、pageSize は 1～50 です。

●ライセンス

このプラグインのライセンスは吉里吉里本体に準拠してください。
動作に必要な STOVE のランタイム DLL (BaseSDK.dll) については STOVE の規約に従って扱って下さい
