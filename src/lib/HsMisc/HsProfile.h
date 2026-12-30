#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsProfile.h
//	目的		:	INI形式の設定ファイル(旧 CHsProfile のファイル版)。
//					読み方は Win32 の GetPrivateProfileString と同じ。
//					読込み、書換え、保存の順に使う。保存するまでファイルは変わらない
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/base/HsString.h"
#include "lib/base/HsStringArray.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	設定ファイルの文字コード
//---------------------------------------------------------------------------------------------------------------------
enum class EHsTextEncoding
{
	Sjis,		// Shift_JIS(CP932)
	Utf8,		// BOM なしの UTF-8
	Utf8Bom,	// BOM 付きの UTF-8
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsProfileクラスの宣言。INI形式の設定ファイルの読み書き
// [備考]	コピー禁止。中身は CImpl が持つ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsProfile
{
public:
	CHsProfile();
	~CHsProfile();
	CHsProfile(const CHsProfile&) = delete;
	CHsProfile& operator=(const CHsProfile&) = delete;

	//	ファイルがなければ空の内容で true。読めないときは false で、Save も失敗する
	bool				Load(const char* pszUtf8Path);
	//	メモリ上のファイルの内容を読む。パスがないので Save は失敗する
	bool				LoadMemory(const void* pData, int64_t nSize);
	//	空の内容から作る。旧版のファイルを消してから書く操作に使う
	void				Create(const char* pszUtf8Path, EHsTextEncoding eEncoding = EHsTextEncoding::Sjis);
	//	一時ファイルに書いて置き換える。失敗したら元のファイルは変わらない。
	//	元の文字コードで表せない文字がある場合も失敗
	bool				Save() const;
	EHsTextEncoding		GetEncoding() const;	// 読み込んだ(または指定した)文字コード

	CHsString			GetString(const char* pszSec, const char* pszKey, const char* pszDefault = "") const;	// 値を文字列で返す。キーがなければ pszDefault
	int					GetInt(const char* pszSec, const char* pszKey, int nDefault) const;						// 値を整数で返す。キーがないか空なら nDefault
	//	改行などで行が壊れる名前や値は false
	bool				WriteString(const char* pszSec, const char* pszKey, const char* pszValue);
	//	読み直して同じ文字列になる、書く値を作る。両端に引用符か空白のある値だけを、引用符で囲む
	static CHsString	Quote(const char* pszValue);
	bool				HasKey(const char* pszSec, const char* pszKey) const;	// キーがあるか
	//	出現順。重複も含む
	void				GetSectionNames(CHsStringArray& aNames) const;
	void				GetKeyNames(const char* pszSec, CHsStringArray& aNames) const;	// 指定のセクションのキー名

	//	値がない、または解釈できないときは、引数を変えないか、旧版と同じ値にする
	void				GetB(const char* pszSec, const char* pszKey, bool& bValue) const;
	void				Get(const char* pszSec, const char* pszKey, CHsString& strValue) const;	// ';' 以降は捨てる
	void				Get(const char* pszSec, const char* pszKey, int& nValue) const;
	void				Get(const char* pszSec, const char* pszKey, double& dValue) const;
	void				Get(const char* pszSec, const char* pszKey, float& fValue) const;
	void				GetCol(const char* pszSec, const char* pszKey, uint32_t& dwRGB) const;		// 0xRRGGBB

	// 値を書く。セクションやキーがなければ追加する
	void				SetB(const char* pszSec, const char* pszKey, bool bValue);
	void				Set(const char* pszSec, const char* pszKey, const char* pszValue);
	void				Set(const char* pszSec, const char* pszKey, int nValue);
	void				Set(const char* pszSec, const char* pszKey, double dValue);				// %g
	void				SetCol(const char* pszSec, const char* pszKey, uint32_t dwRGB);

	//	キー名に番号を付ける
	void				GetKN(const char* pszSec, const char* pszKey, int nNo, CHsString& strValue) const;
	void				GetKN(const char* pszSec, const char* pszKey, int nNo, int& nValue) const;
	void				SetKN(const char* pszSec, const char* pszKey, int nNo, const char* pszValue);
	void				SetKN(const char* pszSec, const char* pszKey, int nNo, int nValue);
	//	セクション名に番号を付ける
	void				GetSN(const char* pszSec, const char* pszKey, int nNo, CHsString& strValue) const;
	void				GetSN(const char* pszSec, const char* pszKey, int nNo, int& nValue) const;
	void				GetSN(const char* pszSec, const char* pszKey, int nNo, double& dValue) const;
	void				SetSN(const char* pszSec, const char* pszKey, int nNo, const char* pszValue);
	void				SetSN(const char* pszSec, const char* pszKey, int nNo, int nValue);
	void				SetSN(const char* pszSec, const char* pszKey, int nNo, double dValue);

private:
	struct CImpl;	// 実体(HsProfile.cpp で定義)

	CImpl*				m_pImpl;
};
