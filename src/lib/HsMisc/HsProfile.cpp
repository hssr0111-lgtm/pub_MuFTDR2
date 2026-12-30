//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsProfile.cpp
//	目的		:	INI形式の設定ファイル
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMisc/HsProfile.h"

#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <unordered_map>
#include <vector>

#include "lib/base/HsConv.h"
#include "lib/base/HsFile.h"
#include "lib/base/HsNumText.h"
#include "platform/HsPlatform.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	読み書きの定数
	//-----------------------------------------------------------------------------------------------------------------
	constexpr int64_t	MAX_FILE_SIZE	= 64 * 1024 * 1024;	// 読み込むファイルの大きさの上限 [byte]
	constexpr int		MAX_TEMP_FILES	= 100;				// 一時ファイルの名前を試す回数
	const char			UTF8_BOM[]		= "\xEF\xBB\xBF";	// UTF-8 の BOM

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	ファイルの1行
	//-----------------------------------------------------------------------------------------------------------------
	struct Line
	{
		std::string	strRaw;				// ファイルのままのbyte列(改行は含まない)
		std::string	strText;			// UTF-8
		std::string	strEol;					// 行末の改行コード。最後の行になければ空
		bool		bModified	= false;	// true:内容を変えた行。保存のときは strText から作る
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1つのセクションの索引
	//-----------------------------------------------------------------------------------------------------------------
	struct Section
	{
		size_t									nInsert	= 0;	// 新しいキーを入れる行
		std::unordered_map<std::string, size_t>	keys;			// 小文字のキー名から行番号
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsSpace
	// [機能]	前後を削る対象の空白文字かを調べる
	// [引数]	c	: 文字
	// [戻値]	true:空白、タブ、改行などの制御文字、または 0x1A
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsSpace(char c)
	{
		return c == ' ' || (c >= '\t' && c <= '\r') || c == 0x1A;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Trim
	// [機能]	前後の空白文字を取り除く
	// [引数]	str	: 対象の文字列
	// [戻値]	取り除いた文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Trim(const std::string& str)
	{
		size_t	nTop	= 0;
		size_t	nEnd	= str.size();
		while (nTop < nEnd && IsSpace(str[nTop]))
		{
			++nTop;
		}
		while (nEnd > nTop && IsSpace(str[nEnd - 1]))
		{
			--nEnd;
		}
		return str.substr(nTop, nEnd - nTop);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Lower
	// [機能]	小文字にする
	// [引数]	str	: 対象の文字列
	// [戻値]	小文字にした文字列
	// [備考]	大文字小文字を同一視するのはASCIIだけ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Lower(std::string str)
	{
		for (char& c : str)
		{
			if (c >= 'A' && c <= 'Z')
			{
				c = static_cast<char>(c - 'A' + 'a');
			}
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Name
	// [機能]	セクション名やキー名の引数を、前後の空白を除いた文字列にする
	// [引数]	psz	: 名前。nullptr は空文字列とする
	// [戻値]	整えた名前
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Name(const char* psz)
	{
		return Trim(psz ? psz : "");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Visible
	// [機能]	行のうち、解釈の対象になる部分を返す
	// [引数]	str	: 行の文字列
	// [戻値]	最初の NUL より前の部分
	// [備考]	NUL より後ろは読まない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Visible(const std::string& str)
	{
		return str.substr(0, str.find('\0'));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsHeader
	// [機能]	行がセクションの見出しかを調べて、セクション名を取り出す
	// [引数]	strLine	: 行(UTF-8)
	//			strName	: セクション名を返す。見出しでなければ変えない
	// [戻値]	true:見出し('[' で始まる)、false:それ以外
	// [備考]	']' がなければ、'[' より後ろの全部を名前とする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsHeader(const std::string& strLine, std::string& strName)
	{
		const std::string	str	= Trim(Visible(strLine));
		if (str.empty() || str[0] != '[')
		{
			return false;
		}
		const size_t	nEnd	= str.find(']');
		strName = Trim(str.substr(1, nEnd == std::string::npos ? std::string::npos : nEnd - 1));
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsKeyLine
	// [機能]	行が「キー=値」の形かを調べて、キーと値を取り出す
	// [引数]	strLine		: 行(UTF-8)
	//			strKey		: キー名を返す
	//			strValue	: 値を返す。全体を囲む引用符は外す
	// [戻値]	true:キーの行、false:空行、';' のコメント、見出し、'=' のない行
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsKeyLine(const std::string& strLine, std::string& strKey, std::string& strValue)
	{
		// 対象外の行を除く-------------------------------------------------------------------------
		const std::string	str	= Trim(Visible(strLine));
		if (str.empty() || str[0] == ';' || str[0] == '[')
		{
			return false;
		}
		const size_t	nPos	= str.find('=');
		if (nPos == std::string::npos)
		{
			return false;
		}
		// '=' の前後に分ける-----------------------------------------------------------------------
		strKey		= Trim(str.substr(0, nPos));
		strValue	= Trim(str.substr(nPos + 1));
		if (strValue.size() >= 2 && (strValue.front() == '"' || strValue.front() == '\'') && strValue.back() == strValue.front())
		{
			strValue = strValue.substr(1, strValue.size() - 2);
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseInt
	// [機能]	文字列を整数にする(GetPrivateProfileInt の解釈)
	// [引数]	p	: 値の文字列
	// [戻値]	解釈した値。数字がなければ 0
	// [備考]	符号と、0x 0o 0b の接頭辞を認める。32bit を超えた分は捨てる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int ParseInt(const char* p)
	{
		// 空白と符号-------------------------------------------------------------------------------
		while (*p && IsSpace(*p))
		{
			++p;
		}
		const bool	bNegative	= *p == '-';
		if (*p == '-' || *p == '+')
		{
			++p;
		}
		// 接頭辞で基数を決める---------------------------------------------------------------------
		uint32_t	nBase	= 10;
		if (p[0] == '0' && (p[1] == 'x' || p[1] == 'o' || p[1] == 'b'))
		{
			nBase	= p[1] == 'x' ? 16 : p[1] == 'o' ? 8 : 2;
			p		+= 2;
		}
		// 基数の数字が続く間を読む-----------------------------------------------------------------
		uint32_t	nValue	= 0;
		for (; *p; ++p)
		{
			const char	c		= *p;
			uint32_t	nDigit	= 99;
			if (c >= '0' && c <= '9')		nDigit = static_cast<uint32_t>(c - '0');
			else if (c >= 'a' && c <= 'f')	nDigit = static_cast<uint32_t>(c - 'a' + 10);
			else if (c >= 'A' && c <= 'F')	nDigit = static_cast<uint32_t>(c - 'A' + 10);
			if (nDigit >= nBase)
			{
				break;
			}
			nValue = nValue * nBase + nDigit;
		}
		return static_cast<int>(bNegative ? 0u - nValue : nValue);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Numbered
	// [機能]	名前の後ろに番号を付ける
	// [引数]	psz	: 名前
	//			nNo	: 番号
	// [戻値]	番号を付けた名前
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString Numbered(const char* psz, int nNo)
	{
		CHsString	str;
		str.Format("%s%d", psz, nNo);
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToHsString
	// [機能]	std::string を CHsString にする
	// [引数]	str	: 変換元。途中の '\0' も保つ
	// [戻値]	変換した文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString ToHsString(const std::string& str)
	{
		return CHsString(str.data(), static_cast<int>(str.size()));
	}
}

//---------------------------------------------------------------------------------------------------------------------
//	目的:	CHsProfile の中身。行の並びと、セクションとキーの索引を持つ
//---------------------------------------------------------------------------------------------------------------------
struct CHsProfile::CImpl
{
	std::string									strPath;								// ファイルのパス(UTF-8)。空なら保存できない
	EHsTextEncoding								eEncoding	= EHsTextEncoding::Sjis;	// ファイルの文字コード
	std::vector<Line>							aLine;									// ファイルの行の並び
	bool										bError		= false;	// 読み込めなかった
	mutable bool								bIndexed	= false;	// true:索引が作成済み
	mutable std::unordered_map<std::string, Section>	index;			// 同じ名前は最初のセクションだけ

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CImpl::Index
	// [機能]	索引がなければ、全部の行から作り直す
	// [引数]	なし
	// [戻値]	なし
	// [備考]	同じ名前のセクションもキーも、最初のものだけを登録する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Index() const
	{
		if (bIndexed)
		{
			return;
		}
		// 全部の行を調べる-------------------------------------------------------------------------
		index.clear();
		Section*	pSection	= nullptr;
		std::string	strName, strKey, strValue;
		for (size_t i = 0; i < aLine.size(); ++i)
		{
			if (IsHeader(aLine[i].strText, strName))
			{
				const auto	result	= index.try_emplace(Lower(strName));
				pSection = result.second ? &result.first->second : nullptr;
				if (pSection)
				{
					pSection->nInsert = i + 1;
				}
			}
			else if (pSection && IsKeyLine(aLine[i].strText, strKey, strValue))
			{
				pSection->keys.try_emplace(Lower(strKey), i);
				pSection->nInsert = i + 1;
			}
		}
		bIndexed = true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CImpl::Find
	// [機能]	セクションとキーを指定して値を取り出す
	// [引数]	pszSec		: セクション名(大文字小文字を区別しない)
	//			pszKey		: キー名(大文字小文字を区別しない)
	//			strValue	: 値を返す
	// [戻値]	true:見つかった、false:セクションかキーがない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Find(const char* pszSec, const char* pszKey, std::string& strValue) const
	{
		// 索引からキーの行を探す-------------------------------------------------------------------
		Index();
		const auto	itSec	= index.find(Lower(Name(pszSec)));
		if (itSec == index.end())
		{
			return false;
		}
		const auto	itKey	= itSec->second.keys.find(Lower(Name(pszKey)));
		if (itKey == itSec->second.keys.end())
		{
			return false;
		}
		std::string	strKey;
		return IsKeyLine(aLine[itKey->second].strText, strKey, strValue);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CImpl::Parse
	// [機能]	ファイルの内容を行に分けて aLine に追加し、文字コードを判定する
	// [引数]	strData	: ファイルの内容の全体
	// [戻値]	なし
	// [備考]	行のもとの byte 列と改行コードを残して、変えていない行はそのまま保存できるようにする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Parse(const std::string& strData)
	{
		// 文字コードの判定-------------------------------------------------------------------------
		size_t	nTop	= 0;
		if (strData.compare(0, 3, UTF8_BOM) == 0)
		{
			eEncoding	= EHsTextEncoding::Utf8Bom;
			nTop		= 3;
		}
		else
		{
			// ASCIIだけのファイルは Shift_JIS として扱う
			bool	bHigh	= false;
			for (const char c : strData)
			{
				bHigh = bHigh || static_cast<unsigned char>(c) >= 0x80;
			}
			eEncoding = bHigh && CHsConv::IsValidUtf8(strData.data(), static_cast<int>(strData.size()))
				? EHsTextEncoding::Utf8 : EHsTextEncoding::Sjis;
		}
		// 1行ずつ取り出す==========================================================================
		while (nTop < strData.size())
		{
			size_t	nEnd	= strData.find_first_of("\r\n", nTop);
			if (nEnd == std::string::npos)
			{
				nEnd = strData.size();
			}
			// UTF-8 の文字列を作る-----------------------------------------------------------------
			Line	line;
			line.strRaw = strData.substr(nTop, nEnd - nTop);
			if (eEncoding == EHsTextEncoding::Sjis)
			{
				const CHsString	str	= CHsConv::SjisToUtf8(line.strRaw.data(), static_cast<int>(line.strRaw.size()));
				line.strText.assign(str.GetData(), static_cast<size_t>(str.GetLength()));
			}
			else
			{
				line.strText = line.strRaw;
			}
			// 改行コードを分けて持つ---------------------------------------------------------------
			nTop = nEnd;
			if (nTop < strData.size())
			{
				const size_t	nEol	= strData.compare(nTop, 2, "\r\n") == 0 ? 2 : 1;
				line.strEol	= strData.substr(nTop, nEol);
				nTop		+= nEol;
			}
			aLine.push_back(std::move(line));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CImpl::Insert
	// [機能]	指定の位置に行を挿入する
	// [引数]	nPos	: 挿入する行番号(0～行数)
	//			strText	: 行の内容(UTF-8、改行なし)
	// [戻値]	なし
	// [備考]	直前の行に改行がなければ付ける。末尾への追加なら索引はそのまま使い、途中なら作り直す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Insert(size_t nPos, const std::string& strText)
	{
		// 行を作って挿入する-----------------------------------------------------------------------
		if (nPos > 0 && aLine[nPos - 1].strEol.empty())
		{
			aLine[nPos - 1].strEol = "\r\n";
		}
		Line	line;
		line.strText	= strText;
		line.strEol		= "\r\n";
		line.bModified	= true;
		if (nPos < aLine.size())
		{
			bIndexed = false;
		}
		aLine.insert(aLine.begin() + static_cast<std::ptrdiff_t>(nPos), std::move(line));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CImpl::Write
	// [機能]	キーの値を書き換える。セクションやキーがなければ追加する
	// [引数]	strSec		: セクション名
	//			strKey		: キー名
	//			strValue	: 値
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Write(const std::string& strSec, const std::string& strKey, const std::string& strValue)
	{
		// セクションがなければ末尾に追加する-------------------------------------------------------
		Index();
		auto	itSec	= index.find(Lower(strSec));
		if (itSec == index.end())
		{
			// 末尾への追加では索引が更新されないので、ここで足す
			Insert(aLine.size(), "[" + strSec + "]");
			itSec = index.try_emplace(Lower(strSec)).first;
			itSec->second.nInsert = aLine.size();
		}
		// キーがあれば、'=' より後ろを置き換える---------------------------------------------------
		Section&	section	= itSec->second;
		const auto	itKey	= section.keys.find(Lower(strKey));
		if (itKey != section.keys.end())
		{
			Line&				line	= aLine[itKey->second];
			// 行末の空白は残す(Win32と同じ)
			const size_t		nEq		= line.strText.find('=');
			size_t				nTail	= line.strText.size();
			while (nTail > nEq + 1 && IsSpace(line.strText[nTail - 1]))
			{
				--nTail;
			}
			const std::string	strNew	= line.strText.substr(0, nEq + 1) + strValue + line.strText.substr(nTail);
			if (strNew != line.strText)
			{
				line.strText	= strNew;
				line.bModified	= true;
			}
			return;
		}
		// キーがなければ、セクションの最後に追加する-----------------------------------------------
		const size_t	nPos	= section.nInsert;
		const bool		bAppend	= nPos == aLine.size();
		Insert(nPos, strKey + "=" + strValue);
		if (bAppend)
		{
			section.keys.emplace(Lower(strKey), nPos);
			section.nInsert = nPos + 1;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CImpl::Build
	// [機能]	保存するファイルの内容を組み立てる
	// [引数]	strData	: 組み立てた内容を返す
	// [戻値]	true:成功、false:Shift_JIS で表せない文字がある
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Build(std::string& strData) const
	{
		// BOM--------------------------------------------------------------------------------------
		strData = eEncoding == EHsTextEncoding::Utf8Bom ? UTF8_BOM : "";
		// 変えていない行はもとの byte 列、変えた行は文字コードに合わせる---------------------------
		for (const Line& line : aLine)
		{
			if (!line.bModified)
			{
				strData += line.strRaw;
			}
			else if (eEncoding != EHsTextEncoding::Sjis)
			{
				strData += line.strText;
			}
			else
			{
				bool			bLossy	= false;
				const CHsString	str		= CHsConv::Utf8ToSjis(line.strText.c_str(), &bLossy);
				if (bLossy)
				{
					return false;
				}
				strData.append(str.GetData(), static_cast<size_t>(str.GetLength()));
			}
			strData += line.strEol;
		}
		return true;
	}
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::CHsProfile
// [機能]	コンストラクター。空の中身を作る
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsProfile::CHsProfile() : m_pImpl(new CImpl)
{
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::~CHsProfile
// [機能]	デストラクター。中身を破棄する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsProfile::~CHsProfile()
{
	delete m_pImpl;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::Create
// [機能]	空の内容から始める
// [引数]	pszUtf8Path	: 保存先のパス(UTF-8)。nullptr は空とする
//			eEncoding	: 保存の文字コード
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::Create(const char* pszUtf8Path, EHsTextEncoding eEncoding)
{
	*m_pImpl			= CImpl();
	m_pImpl->strPath	= pszUtf8Path ? pszUtf8Path : "";
	m_pImpl->eEncoding	= eEncoding;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::Load
// [機能]	設定ファイルを読み込む
// [引数]	pszUtf8Path	: ファイルのパス(UTF-8)
// [戻値]	true:成功(ファイルがない場合は空の内容)、false:読めない
// [備考]	大きさが 64MiB を超えるファイルと UTF-16 は読まない。失敗した後の Save は失敗する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsProfile::Load(const char* pszUtf8Path)
{
	// ファイルがなければ空のまま-------------------------------------------------------------------
	Create(pszUtf8Path);
	if (!HsPlatformFileExists(pszUtf8Path))
	{
		return true;
	}
	// 開いて大きさを調べる-------------------------------------------------------------------------
	m_pImpl->bError = true;
	CHsFile	file;
	if (!file.OpenRead(pszUtf8Path))
	{
		return false;
	}
	const int64_t	nSize	= file.GetSize();
	if (nSize < 0 || nSize > MAX_FILE_SIZE)
	{
		return false;
	}
	// 全体を読んで解析する-------------------------------------------------------------------------
	try
	{
		std::string	strData(static_cast<size_t>(nSize), '\0');
		if (file.Read(strData.data(), nSize) != nSize)
		{
			return false;
		}
		// UTF-16 は扱わない
		if (strData.compare(0, 2, "\xFF\xFE") == 0 || strData.compare(0, 2, "\xFE\xFF") == 0)
		{
			return false;
		}
		m_pImpl->Parse(strData);
	}
	catch (const std::bad_alloc&)
	{
		m_pImpl->aLine.clear();
		return false;
	}
	m_pImpl->bError = false;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::Save
// [機能]	一時ファイルに書いてから、元のファイルと置き換える
// [引数]	なし
// [戻値]	true:成功、false:失敗(元のファイルは変わらない)
// [備考]	読込みに失敗した内容、パスのない内容、元の文字コードで表せない内容は保存しない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsProfile::Save() const
{
	// 保存できる内容を組み立てる-------------------------------------------------------------------
	if (m_pImpl->bError || m_pImpl->strPath.empty())
	{
		return false;
	}
	std::string	strData;
	if (!m_pImpl->Build(strData))
	{
		return false;
	}
	// 使われていない一時ファイル名を探す-----------------------------------------------------------
	std::string	strTemp;
	for (int i = 0; i < MAX_TEMP_FILES; ++i)
	{
		const std::string	str	= m_pImpl->strPath + ".tmp" + std::to_string(i);
		if (!HsPlatformFileExists(str.c_str()))
		{
			strTemp = str;
			break;
		}
	}
	// 書き出して置き換える-------------------------------------------------------------------------
	CHsFile	file;
	if (strTemp.empty() || !file.OpenWrite(strTemp.c_str()))
	{
		return false;
	}
	const int64_t	nSize	= static_cast<int64_t>(strData.size());
	bool			bResult	= file.Write(strData.data(), nSize) == nSize;
	bResult = file.Close() && bResult;
	bResult = bResult && HsPlatformReplaceFile(strTemp.c_str(), m_pImpl->strPath.c_str());
	if (!bResult)
	{
		HsPlatformDeleteFile(strTemp.c_str());
	}
	return bResult;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::LoadMemory
// [機能]	メモリ上のファイルの内容を読み込む
// [引数]	pData	: ファイルの内容
//			nSize	: 大きさ [byte]
// [戻値]	true:成功、false:引数が不正、大きすぎる、UTF-16、またはメモリ不足
// [備考]	パスがないので Save は失敗する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsProfile::LoadMemory(const void* pData, int64_t nSize)
{
	Create("");
	const char*	p	= static_cast<const char*>(pData);
	// 内容の確認-----------------------------------------------------------------------------------
	// UTF-16 は扱わない
	if (nSize < 0 || nSize > MAX_FILE_SIZE || (!p && nSize > 0)
		|| (nSize >= 2 && (std::memcmp(p, "\xFF\xFE", 2) == 0 || std::memcmp(p, "\xFE\xFF", 2) == 0)))
	{
		return false;
	}
	// 解析-----------------------------------------------------------------------------------------
	try
	{
		m_pImpl->Parse(std::string(p, static_cast<size_t>(nSize)));
	}
	catch (const std::bad_alloc&)
	{
		m_pImpl->aLine.clear();
		return false;
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::GetEncoding
// [機能]	文字コードを返す
// [引数]	なし
// [戻値]	読み込んだ(または指定した)文字コード
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsTextEncoding CHsProfile::GetEncoding() const
{
	return m_pImpl->eEncoding;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::GetString
// [機能]	値を文字列で読む
// [引数]	pszSec		: セクション名
//			pszKey		: キー名
//			pszDefault	: キーがないときの値
// [戻値]	値
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsProfile::GetString(const char* pszSec, const char* pszKey, const char* pszDefault) const
{
	std::string	strValue;
	if (!m_pImpl->Find(pszSec, pszKey, strValue))
	{
		// Win32 は既定値の末尾の空白を除く
		strValue = pszDefault ? pszDefault : "";
		strValue.erase(strValue.find_last_not_of(' ') + 1);
	}
	return ToHsString(strValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::GetInt
// [機能]	値を整数で読む
// [引数]	pszSec		: セクション名
//			pszKey		: キー名
//			nDefault	: キーがないか値が空のときの値
// [戻値]	値
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsProfile::GetInt(const char* pszSec, const char* pszKey, int nDefault) const
{
	std::string	strValue;
	if (!m_pImpl->Find(pszSec, pszKey, strValue) || strValue.empty())
	{
		return nDefault;
	}
	return ParseInt(strValue.c_str());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::HasKey
// [機能]	キーがあるかを調べる
// [引数]	pszSec	: セクション名
//			pszKey	: キー名
// [戻値]	true:ある、false:ない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsProfile::HasKey(const char* pszSec, const char* pszKey) const
{
	std::string	strValue;
	return m_pImpl->Find(pszSec, pszKey, strValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::WriteString
// [機能]	値を文字列で書く
// [引数]	pszSec		: セクション名
//			pszKey		: キー名
//			pszValue	: 値。nullptr は空とする
// [戻値]	true:成功、false:行が壊れる名前か値
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsProfile::WriteString(const char* pszSec, const char* pszKey, const char* pszValue)
{
	// 名前を整えて、使えない文字を調べる-----------------------------------------------------------
	const std::string	strSec		= Name(pszSec);
	const std::string	strKey		= Name(pszKey);
	const std::string	strValue	= pszValue ? pszValue : "";
	if (strSec.find_first_of("]\r\n") != std::string::npos || strKey.empty() || strKey[0] == ';' || strKey[0] == '['
		|| strKey.find_first_of("=\r\n") != std::string::npos || strValue.find_first_of("\r\n") != std::string::npos)
	{
		return false;
	}
	m_pImpl->Write(strSec, strKey, strValue);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::Quote
// [機能]	読み直して同じ文字列になる、書く値を作る
// [引数]	pszValue	: 値。nullptr は空とする
// [戻値]	書く値
// [備考]	読むときに外れるのは、両端の空白と、全体を囲む引用符1組。そのままで変わらない値は囲まない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsProfile::Quote(const char* pszValue)
{
	const std::string	str	= pszValue ? pszValue : "";
	std::string			strKey, strRead;
	return IsKeyLine("K=" + str, strKey, strRead) && strRead == str ? ToHsString(str) : ToHsString('"' + str + '"');
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::GetSectionNames
// [機能]	全部のセクション名を出現順に取り出す
// [引数]	aNames	: セクション名を返す。重複も含む
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::GetSectionNames(CHsStringArray& aNames) const
{
	aNames.RemoveAll();
	std::string	strName;
	for (const Line& line : m_pImpl->aLine)
	{
		if (IsHeader(line.strText, strName))
		{
			aNames.Add(ToHsString(strName));
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::GetKeyNames
// [機能]	指定のセクションのキー名を出現順に取り出す
// [引数]	pszSec	: セクション名
//			aNames	: キー名を返す。重複も含む
// [戻値]	なし
// [備考]	同じ名前のセクションが複数あれば、最初のものだけを調べる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::GetKeyNames(const char* pszSec, CHsStringArray& aNames) const
{
	aNames.RemoveAll();
	const std::string	strSec	= Lower(Name(pszSec));
	bool				bIn		= false;
	std::string			strName, strKey, strValue;
	// 見出しを探し、次の見出しまでのキーを集める---------------------------------------------------
	for (const Line& line : m_pImpl->aLine)
	{
		if (IsHeader(line.strText, strName))
		{
			if (bIn)
			{
				break;
			}
			bIn = Lower(strName) == strSec;
		}
		else if (bIn && IsKeyLine(line.strText, strKey, strValue))
		{
			aNames.Add(ToHsString(strKey));
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::GetB
// [機能]	ON/OFF の値を bool で読む
// [引数]	pszSec	: セクション名
//			pszKey	: キー名
//			bValue	: 値が OFF なら false、ON で始まるなら true にする。ほかは変えない
// [戻値]	なし
// [備考]	大文字小文字は区別しない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::GetB(const char* pszSec, const char* pszKey, bool& bValue) const
{
	CHsString	str	= GetString(pszSec, pszKey).Left(3);
	str.MakeUpper();
	if (str == "OFF")
	{
		bValue = false;
	}
	if (str.Left(2) == "ON")
	{
		bValue = true;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::Get
// [機能]	値を文字列で読む。';' 以降は捨てる
// [引数]	pszSec		: セクション名
//			pszKey		: キー名
//			strValue	: 値を返す。キーがなければ元の値を既定値にする
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::Get(const char* pszSec, const char* pszKey, CHsString& strValue) const
{
	const CHsString	str		= GetString(pszSec, pszKey, strValue);
	const int		nPos	= str.Find(';');
	strValue = nPos < 0 ? str : str.Left(nPos);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::Get
// [機能]	値を整数で読む
// [引数]	pszSec	: セクション名
//			pszKey	: キー名
//			nValue	: 値を返す。キーがないか空なら変えない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::Get(const char* pszSec, const char* pszKey, int& nValue) const
{
	nValue = GetInt(pszSec, pszKey, nValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::Get
// [機能]	値を double で読む
// [引数]	pszSec	: セクション名
//			pszKey	: キー名
//			dValue	: 値を返す。キーがないか空なら変えない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::Get(const char* pszSec, const char* pszKey, double& dValue) const
{
	const CHsString	str	= GetString(pszSec, pszKey);
	if (!str.IsEmpty())
	{
		dValue = std::atof(str);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::Get
// [機能]	値を float で読む
// [引数]	pszSec	: セクション名
//			pszKey	: キー名
//			fValue	: 値を返す。キーがないか空なら変えない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::Get(const char* pszSec, const char* pszKey, float& fValue) const
{
	const CHsString	str	= GetString(pszSec, pszKey);
	if (!str.IsEmpty())
	{
		fValue = static_cast<float>(std::atof(str));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::GetCol
// [機能]	「R??? G??? B???」の形の色を読む
// [引数]	pszSec	: セクション名
//			pszKey	: キー名
//			dwRGB	: 色(0xRRGGBB)を返す。値が 13 文字より短ければ変えない
// [戻値]	なし
// [備考]	見つからない成分は 0 にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::GetCol(const char* pszSec, const char* pszKey, uint32_t& dwRGB) const
{
	// 値を読んで長さを確認する---------------------------------------------------------------------
	CHsString	str;
	Get(pszSec, pszKey, str);
	const int	nLen	= str.GetLength();
	if (nLen < 13)
	{
		return;
	}
	// 成分ごとに、文字の後ろの数値を取り出す-------------------------------------------------------
	str.MakeUpper();
	const auto	Component	= [&](char c)
	{
		const int	nPos	= str.Find(c);
		return (nPos >= 0 && nPos < nLen - 3) ? static_cast<uint32_t>(static_cast<uint8_t>(str.Mid(nPos + 1).Int())) : 0u;
	};
	dwRGB = (Component('R') << 16) | (Component('G') << 8) | Component('B');
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::SetB
// [機能]	bool の値を ON/OFF で書く
// [引数]	pszSec	: セクション名
//			pszKey	: キー名
//			bValue	: 値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::SetB(const char* pszSec, const char* pszKey, bool bValue)
{
	WriteString(pszSec, pszKey, bValue ? "ON" : "OFF");
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::Set
// [機能]	文字列の値を書く
// [引数]	pszSec		: セクション名
//			pszKey		: キー名
//			pszValue	: 値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::Set(const char* pszSec, const char* pszKey, const char* pszValue)
{
	WriteString(pszSec, pszKey, pszValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::Set
// [機能]	整数の値を書く
// [引数]	pszSec	: セクション名
//			pszKey	: キー名
//			nValue	: 値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::Set(const char* pszSec, const char* pszKey, int nValue)
{
	CHsString	str;
	str.Format("%d", nValue);
	WriteString(pszSec, pszKey, str);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::Set
// [機能]	実数の値を %g の形式で書く
// [引数]	pszSec	: セクション名
//			pszKey	: キー名
//			dValue	: 値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::Set(const char* pszSec, const char* pszKey, double dValue)
{
	WriteString(pszSec, pszKey, HsFormatG(dValue));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::SetCol
// [機能]	色を「R??? G??? B???」の形で書く
// [引数]	pszSec	: セクション名
//			pszKey	: キー名
//			dwRGB	: 色(0xRRGGBB)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::SetCol(const char* pszSec, const char* pszKey, uint32_t dwRGB)
{
	CHsString	str;
	str.Format("R%03d G%03d B%03d", static_cast<int>((dwRGB >> 16) & 0xFF), static_cast<int>((dwRGB >> 8) & 0xFF),
		static_cast<int>(dwRGB & 0xFF));
	WriteString(pszSec, pszKey, str);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::GetKN
// [機能]	番号を付けたキーの値を文字列で読む
// [引数]	pszSec		: セクション名
//			pszKey		: キー名の番号より前の部分
//			nNo			: 番号
//			strValue	: 値を返す
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::GetKN(const char* pszSec, const char* pszKey, int nNo, CHsString& strValue) const
{
	Get(pszSec, Numbered(pszKey, nNo), strValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::GetKN
// [機能]	番号を付けたキーの値を整数で読む
// [引数]	pszSec	: セクション名
//			pszKey	: キー名の番号より前の部分
//			nNo		: 番号
//			nValue	: 値を返す
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::GetKN(const char* pszSec, const char* pszKey, int nNo, int& nValue) const
{
	Get(pszSec, Numbered(pszKey, nNo), nValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::SetKN
// [機能]	番号を付けたキーに文字列の値を書く
// [引数]	pszSec		: セクション名
//			pszKey		: キー名の番号より前の部分
//			nNo			: 番号
//			pszValue	: 値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::SetKN(const char* pszSec, const char* pszKey, int nNo, const char* pszValue)
{
	Set(pszSec, Numbered(pszKey, nNo), pszValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::SetKN
// [機能]	番号を付けたキーに整数の値を書く
// [引数]	pszSec	: セクション名
//			pszKey	: キー名の番号より前の部分
//			nNo		: 番号
//			nValue	: 値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::SetKN(const char* pszSec, const char* pszKey, int nNo, int nValue)
{
	Set(pszSec, Numbered(pszKey, nNo), nValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::GetSN
// [機能]	番号を付けたセクションの値を文字列で読む
// [引数]	pszSec		: セクション名の番号より前の部分
//			pszKey		: キー名
//			nNo			: 番号
//			strValue	: 値を返す
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::GetSN(const char* pszSec, const char* pszKey, int nNo, CHsString& strValue) const
{
	Get(Numbered(pszSec, nNo), pszKey, strValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::GetSN
// [機能]	番号を付けたセクションの値を整数で読む
// [引数]	pszSec	: セクション名の番号より前の部分
//			pszKey	: キー名
//			nNo		: 番号
//			nValue	: 値を返す
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::GetSN(const char* pszSec, const char* pszKey, int nNo, int& nValue) const
{
	Get(Numbered(pszSec, nNo), pszKey, nValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::GetSN
// [機能]	番号を付けたセクションの値を double で読む
// [引数]	pszSec	: セクション名の番号より前の部分
//			pszKey	: キー名
//			nNo		: 番号
//			dValue	: 値を返す
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::GetSN(const char* pszSec, const char* pszKey, int nNo, double& dValue) const
{
	Get(Numbered(pszSec, nNo), pszKey, dValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::SetSN
// [機能]	番号を付けたセクションに文字列の値を書く
// [引数]	pszSec		: セクション名の番号より前の部分
//			pszKey		: キー名
//			nNo			: 番号
//			pszValue	: 値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::SetSN(const char* pszSec, const char* pszKey, int nNo, const char* pszValue)
{
	Set(Numbered(pszSec, nNo), pszKey, pszValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::SetSN
// [機能]	番号を付けたセクションに整数の値を書く
// [引数]	pszSec	: セクション名の番号より前の部分
//			pszKey	: キー名
//			nNo		: 番号
//			nValue	: 値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::SetSN(const char* pszSec, const char* pszKey, int nNo, int nValue)
{
	Set(Numbered(pszSec, nNo), pszKey, nValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProfile::SetSN
// [機能]	番号を付けたセクションに実数の値を書く
// [引数]	pszSec	: セクション名の番号より前の部分
//			pszKey	: キー名
//			nNo		: 番号
//			dValue	: 値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProfile::SetSN(const char* pszSec, const char* pszKey, int nNo, double dValue)
{
	Set(Numbered(pszSec, nNo), pszKey, dValue);
}
