#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsFile.h
//	目的		:	バイナリファイルの入出力。パスはUTF-8。ファイルは必ずこのクラスで開く
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>
#include <cstdio>

#include "lib/base/HsString.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsFileクラスの宣言。バイナリファイルの入出力
// [備考]	コピー禁止。パスは UTF-8。閉じ忘れはデストラクターで閉じる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsFile
{
public:
	CHsFile() = default;
	~CHsFile();
	CHsFile(const CHsFile&) = delete;
	CHsFile& operator=(const CHsFile&) = delete;

	bool		OpenRead(const char* pszUtf8Path);		// 読込み用に開く
	bool		OpenWrite(const char* pszUtf8Path);		// 既存の内容は消える
	bool		OpenNew(const char* pszUtf8Path);		// 同じ名前のファイルがあれば失敗する
	bool		Close();								// 書込みの失敗があれば false
	bool		IsOpen() const							{ return m_fp != nullptr;	}

	int64_t		Read(void* pBuf, int64_t nBytes);		// 戻値は実際のバイト数
	int64_t		Write(const void* pBuf, int64_t nBytes);	// 戻値は実際のバイト数

	bool		Seek(int64_t nOffset, int nOrigin = SEEK_SET);	// 読み書きの位置を移動する
	int64_t		GetPos() const;							// 失敗は -1
	int64_t		GetSize() const;						// 失敗は -1
	bool		Flush();								// OS へ書き出す
	bool		Sync();									// ディスクまで書き出す
	bool		HasError() const						{ return m_bError;			}	// 次に開くまで保持する

private:
	bool		Open(const char* pszUtf8Path, const char* pszMode);	// モードを指定して開く

	FILE*		m_fp		= nullptr;	// 開いているファイル。nullptr なら開いていない
	bool		m_bError	= false;	// 開いてから失敗があったら true
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	一時ファイルからの置き換え(CHsSafeFile::Commit)の結果
//---------------------------------------------------------------------------------------------------------------------
enum class EHsCommitResult
{
	Ok,					// 成功
	WriteError,			// 書込みに失敗した(ディスクの空きがないなど)
	ReplaceError,		// 置き換えられない(他のアプリが使用中、読取り専用など)
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsSafeFileクラスの宣言。同じフォルダーの一時ファイルに書き、Commit で目的のファイルと置き換える
// [備考]	Commit が成功しない限り元のファイルは変わらず、一時ファイルは破棄のときに消える。コピー禁止
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsSafeFile
{
public:
	CHsSafeFile() = default;
	~CHsSafeFile()										{ Discard();	}	// 確定していない一時ファイルは削除する
	CHsSafeFile(const CHsSafeFile&) = delete;
	CHsSafeFile& operator=(const CHsSafeFile&) = delete;

	bool				Open(const char* pszUtf8Path);	// 一時ファイルを作れなければ false
	CHsFile&			File()							{ return m_file;	}	// 一時ファイル。書込みに使う
	EHsCommitResult		Commit();												// 目的のファイルと置き換える
	void				Discard();												// 一時ファイルを削除する

private:
	CHsFile		m_file;			// 一時ファイル
	CHsString	m_strPath;		// 目的のファイルのパス
	CHsString	m_strTemp;		// 空なら作っていない
};
