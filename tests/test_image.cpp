//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_image.cpp
//	目的		:	TMDイメージの組立てと、CHsDataMF::LoadImage の試験
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstring>

#include "import/HsTmdImage.h"
#include "lib/HsMeas/HsDataMF.h"
#include "HsTest.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestPutField
	// [機能]	固定長の欄への文字列の書き込みと読み出し(長さ超過、全角の切れ目、終端なし)を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestPutField()
	{
		char	field[8];
		std::memset(field, 'x', sizeof(field));
		CHsTmdImage::PutField(field, 8, "ab");
		HS_CHECK(std::memcmp(field, "ab\0\0\0\0\0\0", 8) == 0);
		CHsTmdImage::PutField(field, 5, "日本語");			// Shift_JIS は1文字2byte
		HS_CHECK(std::strlen(field) == 4 && CHsTmdImage::GetField(field, 5) == "日本");
		CHsTmdImage::PutField(field, 4, "日本語");			// 2文字目は途中で切らない
		HS_CHECK(std::strlen(field) == 2 && CHsTmdImage::GetField(field, 4) == "日");
		CHsTmdImage::PutField(field, 1, "a");
		HS_CHECK(field[0] == '\0');
		// 終端のない欄は全長
		std::memcpy(field, "abcdefgh", 8);
		HS_CHECK(CHsTmdImage::GetField(field, 8) == "abcdefgh");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLoadImage
	// [機能]	TMDのイメージを組み立てて CHsDataMF::LoadImage で読めることと、失敗の場合を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLoadImage()
	{
		// 2チャンネル、3ステップのイメージを作る---------------------------------------------------
		CHsTmdImage		image;
		HS_CHECK(image.AddData(4) == nullptr);			// Create の前は追加できない
		HSS_TMD_HEADER	header	= {};
		std::memcpy(header.szMagic, HS_TMD_MAGIC_MK1, sizeof(HS_TMD_MAGIC_MK1));
		header.fSmpRate		= 10.0f;
		header.cSmpRateType	= HS_TMD_TIME_SEC;
		header.dwStepSize	= 4;
		header.dwStepNum	= 3;
		HS_CHECK(image.Create(header, 2));
		HSS_TMD_DATAINFO	info	= {};
		info.cDataType	= HS_TMD_TYPE_U16;
		info.fSlope		= 1.0f;
		info.fMax		= 1.0f;
		info.fFull		= 1.0f;
		CHsTmdImage::PutField(info.szTagName, sizeof(info.szTagName), "温度");
		HS_CHECK(image.SetChannel(0, info) && image.SetChannel(1, info) && !image.SetChannel(2, info));
		HS_CHECK(image.GetHeader().dwChNum == 2 && image.GetChannel(1).cDataType == HS_TMD_TYPE_U16);
		for (uint16_t i = 0; i < 3; ++i)
		{
			uint8_t*		p			= image.AddData(4);
			const uint16_t	awValue[2]	= { i, static_cast<uint16_t>(i * 100) };
			HS_CHECK(p != nullptr);
			if (p)
			{
				std::memcpy(p, awValue, sizeof(awValue));
			}
		}
		HS_CHECK(image.GetSize() == 634 + 260 * 2 + 12);

		// 読み込んだ内容---------------------------------------------------------------------------
		CHsDataMF	mf;
		HS_CHECK(mf.LoadImage(image.GetData(), image.GetSize(), "a.txt") == EHsLoadResult::Ok);
		HS_CHECK(mf.GetChannels() == 2 && mf.GetAbsSteps() == 3 && !mf.IsTruncated());
		HS_CHECK(mf.GetData(1, 2) == 200.0 && mf.GetFileName() == "a.txt" && mf.GetChannel(0).GetTagName() == "温度");

		// 失敗のときは前の内容を保つ---------------------------------------------------------------
		HS_CHECK(mf.LoadImage(nullptr, 100, "b") == EHsLoadResult::NotTmd);
		HS_CHECK(mf.LoadImage(image.GetData(), 3, "b") == EHsLoadResult::NotTmd);
		HS_CHECK(mf.LoadImage(image.GetData(), 100, "b") == EHsLoadResult::Corrupt);
		HS_CHECK(mf.LoadImage(image.GetData(), 634 + 260 * 2, "b") == EHsLoadResult::Corrupt);
		HS_CHECK(mf.GetAbsSteps() == 3 && mf.GetFileName() == "a.txt");
		// データの不足は、読めた分まで-------------------------------------------------------------
		HS_CHECK(mf.LoadImage(image.GetData(), image.GetSize() - 1, "c") == EHsLoadResult::Ok);
		HS_CHECK(mf.GetAbsSteps() == 2 && mf.IsTruncated());
		// 圧縮されたイメージは扱わない-------------------------------------------------------------
		HSS_TMD_HEADER	packed	= image.GetHeader();
		packed.nType = HS_TMD_COMPRESS_NIFSQ8;
		image.SetHeader(packed);
		HS_CHECK(mf.LoadImage(image.GetData(), image.GetSize(), "d") == EHsLoadResult::Corrupt);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestImage
// [機能]	TMDイメージの試験を実行する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void TestImage()
{
	TestPutField();
	TestLoadImage();
}
