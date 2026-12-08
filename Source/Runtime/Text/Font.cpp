#include "EnginePCH.h"
#include "Font.h"

bool UFont::LoadFontAtlasJson(const FString& JsonPath)
{
	std::ifstream File(JsonPath);
	if (!File.is_open())
	{
		return false;
	}

	// Content folders also contain sprite and gameplay JSON, not just font atlases.
	const json Root = json::parse(File, nullptr, false);
	if (!Root.is_object() || !Root.contains("atlas") || !Root["atlas"].is_object()
		|| !Root.contains("metrics") || !Root["metrics"].is_object()
		|| !Root.contains("glyphs") || !Root["glyphs"].is_array()
		|| (Root.contains("kerning") && !Root["kerning"].is_array()))
	{
		return false;
	}

	// Commit only after the whole atlas has been read successfully.
	TMap<uint32, FGlyphInfo> NewGlyphMap;
	TMap<uint64, float> NewKerningMap;
	try
	{
		const auto& AtlasJson = Root.at("atlas");
		const float NewWidth = AtlasJson.at("width").get<float>();
		const float NewHeight = AtlasJson.at("height").get<float>();
		const float NewDistanceRange = AtlasJson.at("distanceRange").get<float>();
		const float NewLineHeight = Root.at("metrics").at("lineHeight").get<float>();
		if (!(NewWidth > 0.0f) || !(NewHeight > 0.0f) || !(NewDistanceRange > 0.0f) || !(NewLineHeight > 0.0f))
		{
			return false;
		}

		// yOrigin 체크: "bottom"이 아니면 V 계산 로직을 반대로 해야 함
		bool bYOriginBottom = AtlasJson.value("yOrigin", "bottom") == "bottom";

		for (const auto& GlyphJson : Root["glyphs"])
		{
			FGlyphInfo Glyph;
			uint32 Unicode = GlyphJson.at("unicode").get<uint32>();
			Glyph.Advance = GlyphJson.at("advance").get<float>();

			if (GlyphJson.contains("planeBounds") && GlyphJson.contains("atlasBounds"))
			{
				const auto& PB = GlyphJson["planeBounds"];
				Glyph.PlaneLeft = PB.at("left").get<float>();
				Glyph.PlaneBottom = PB.at("bottom").get<float>();
				Glyph.PlaneRight = PB.at("right").get<float>();
				Glyph.PlaneTop = PB.at("top").get<float>();

				const auto& AB = GlyphJson["atlasBounds"];
				Glyph.AtlasLeft = AB.at("left").get<float>();
				Glyph.AtlasBottom = AB.at("bottom").get<float>();
				Glyph.AtlasRight = AB.at("right").get<float>();
				Glyph.AtlasTop = AB.at("top").get<float>();

				Glyph.bHasBounds = true;
			}

			NewGlyphMap.Add(Unicode, Glyph);
		}

		// kerning (선택 사항 - 있으면 파싱)
		if (Root.contains("kerning"))
		{
			for (const auto& KerningJson : Root["kerning"])
			{
				uint32 U1 = KerningJson.at("unicode1").get<uint32>();
				uint32 U2 = KerningJson.at("unicode2").get<uint32>();
				float Adv = KerningJson.at("advance").get<float>();

				uint64 Key = ((uint64)U1 << 32) | U2;
				NewKerningMap.Add(Key, Adv);
			}
		}

		Width = NewWidth;
		Height = NewHeight;
		DistanceRange = NewDistanceRange;
		LineHeight = NewLineHeight;
		GlyphMap = std::move(NewGlyphMap);
		KerningMap = std::move(NewKerningMap);
		return true;
	}
	catch (const json::exception&)
	{
		return false;
	}
}
