#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	HsTestNetcdf.h
//	目的		:	NetCDF の試験用の小さいファイルを、C API で作る
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <netcdf.h>

#include "HsTest.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	作るファイルの形式(nc_create の指定)
//---------------------------------------------------------------------------------------------------------------------
constexpr int	HS_NC_FORMATS[]	= { 0, NC_64BIT_OFFSET, NC_64BIT_DATA, NC_NETCDF4 };

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	試験用の NetCDF ファイルを書く。失敗は HS_CHECK で数える
// [備考]	パスは ASCII にすること。日本語のパスは、作ってから写す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsTestNc
{
public:
	CHsTestNc(const std::string& strPath, int nMode)	{ Ok(nc_create(strPath.c_str(), NC_CLOBBER | nMode, &m_nId));	}
	~CHsTestNc()										{ Close();	}
	CHsTestNc(const CHsTestNc&) = delete;
	CHsTestNc& operator=(const CHsTestNc&) = delete;

	int		GetId() const								{ return m_nId;	}
	void	Ok(int nStatus)
	{
		if (nStatus != NC_NOERR)
		{
			std::printf("nc: %s\n", nc_strerror(nStatus));
		}
		HS_CHECK(nStatus == NC_NOERR);
	}

	void Close()
	{
		if (m_nId >= 0)
		{
			Ok(nc_close(m_nId));
			m_nId = -1;
		}
	}
	int Dim(const char* pszName, size_t nLen, int nGroup = -1)
	{
		int	nDim	= -1;
		Ok(nc_def_dim(nGroup < 0 ? m_nId : nGroup, pszName, nLen, &nDim));
		return nDim;
	}
	int Var(const char* pszName, nc_type nType, const std::vector<int>& anDim, int nGroup = -1)
	{
		int	nVar	= -1;
		Ok(nc_def_var(nGroup < 0 ? m_nId : nGroup, pszName, nType, static_cast<int>(anDim.size()), anDim.data(), &nVar));
		return nVar;
	}
	void Text(int nVar, const char* pszName, const char* psz, int nGroup = -1)
	{
		Ok(nc_put_att_text(nGroup < 0 ? m_nId : nGroup, nVar, pszName, std::strlen(psz), psz));
	}
	// 変数と同じ型の属性
	template <class TYPE>
	void Att(int nVar, const char* pszName, nc_type nType, const std::vector<TYPE>& aValue, int nGroup = -1)
	{
		Ok(nc_put_att(nGroup < 0 ? m_nId : nGroup, nVar, pszName, nType, aValue.size(), aValue.data()));
	}
	// 定義を終える。定義中でなければ何もしない
	void EndDef()
	{
		const int	nStatus	= nc_enddef(m_nId);
		HS_CHECK(nStatus == NC_NOERR || nStatus == NC_ENOTINDEFINE);
	}
	// 先頭から anCount の範囲に書く。double の値を変数の型に直す
	void Put(int nVar, const std::vector<size_t>& anCount, const std::vector<double>& adValue, int nGroup = -1)
	{
		const std::vector<size_t>	anStart(anCount.size(), 0);
		EndDef();
		Ok(nc_put_vara_double(nGroup < 0 ? m_nId : nGroup, nVar, anStart.data(), anCount.data(), adValue.data()));
	}

private:
	int		m_nId	= -1;		// ncid
};
