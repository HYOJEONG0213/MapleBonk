#include "EnginePCH.h"
#include "UI/UIRenderer.h"

#include "Render/RenderCommand.h"
#include "Render/RenderPacket.h"
#include "Render/RenderResourceManager.h"
#include "UI/UIDrawList.h"

void FUIRenderer::Init(uint32 InMaxQuads)
{
	MaxVertices = InMaxQuads * 4;
	MaxIndices = InMaxQuads * 6;

	VertexBuffer = RenderCommand::CreateDynamicVertexBuffer(sizeof(FUIVertex) * MaxVertices, sizeof(FUIVertex));
	IndexBuffer = RenderCommand::CreateDynamicIndexBuffer(MaxIndices);
	ParamBuffer = RenderCommand::CreateConstantBuffer(sizeof(FUIParams));

	Shader = FRenderResourceManager::GetShaderProgram("EngineResources/Shaders/UIShader.hlsl");

	PipelineState.Shader = Shader;
	PipelineState.Topology = EPrimitiveTopology::TriangleList;
	PipelineState.RasterizerState = ERasterizerState::SolidNone; // Y 반전으로 감는 방향이 바뀌므로 컬링 끔
	PipelineState.BlendState = EBlendState::AlphaBlend;
	PipelineState.DepthStencilState = EDepthStencilState::Disabled; // UI는 항상 맨 위
}

void FUIRenderer::Render(const FUIDrawList& DrawList, uint32 Width, uint32 Height,
                         const FViewContext* View, FTexture2D* SceneDepth)
{
	const TArray<FUIVertex>& Vertices = DrawList.GetVertices();
	const TArray<uint32>& Indices = DrawList.GetIndices();
	if (Indices.IsEmpty() || Width == 0 || Height == 0 || !Shader)
		return;

	if (Vertices.Num() > static_cast<int32>(MaxVertices) || Indices.Num() > static_cast<int32>(MaxIndices))
	{
		KRS_LOG(Warning, "UI quad count exceeds buffer ({} quads max)", MaxVertices / 4);
		return;
	}

	RenderCommand::UpdateBufferData(VertexBuffer.get(), Vertices.GetData(), sizeof(FUIVertex) * Vertices.Num());
	RenderCommand::UpdateBufferData(IndexBuffer.get(), Indices.GetData(), sizeof(uint32) * Indices.Num());

	RenderCommand::BindPipelineState(PipelineState);
	RenderCommand::BindSamplerState(0, ESamplerState::LinearClamp, EShaderBindFlagBits::Pixel);
	RenderCommand::BindVertexBuffer(VertexBuffer.get());
	RenderCommand::BindIndexBuffer(IndexBuffer.get());
	if (View && SceneDepth)
		RenderCommand::BindShaderResource(1, SceneDepth, EShaderBindFlagBits::Pixel);

	FUIParams Params;
	Params.InvViewportSize = FVector2(1.0f / Width, 1.0f / Height);

	for (const FUIDrawBatch& Batch : DrawList.GetBatches())
	{
		if (Batch.IndexCount == 0)
			continue;

		Params.OcclusionSample = FVector4(0, 0, 0, 0);
		if (View && SceneDepth && Batch.OcclusionAnchor)
		{
			const FVector Anchor = *Batch.OcclusionAnchor;
			const FVector4 Clip = FVector4(Anchor, 1.0f) * View->ViewProjection;
			if (Clip.W <= 0.0f || Clip.Z < 0.0f || Clip.Z > Clip.W || std::abs(Clip.X) >= Clip.W || std::abs(Clip.Y) >= Clip.W)
				continue;

			// Bias toward the camera so the target's own surface does not hide its label.
			const FVector Biased = Anchor - View->CameraForward * 30.0f;
			const FVector4 BiasedClip = FVector4(Biased, 1.0f) * View->ViewProjection;
			const float Depth = BiasedClip.W > 0.0f ? std::max(BiasedClip.Z / BiasedClip.W, 0.0f) : 0.0f;
			const float X = (Clip.X / Clip.W + 1.0f) * 0.5f * Width;
			const float Y = (1.0f - Clip.Y / Clip.W) * 0.5f * Height;
			Params.OcclusionSample = FVector4(X, Y, Depth, 1.0f);
		}
		Params.PxRange = Batch.PxRange;
		RenderCommand::UpdateBufferData(ParamBuffer.get(), &Params, sizeof(FUIParams));
		RenderCommand::BindConstantBuffer(0, ParamBuffer.get(), EShaderBindFlagBits::Vertex);
		RenderCommand::BindConstantBuffer(0, ParamBuffer.get(), EShaderBindFlagBits::Pixel);
		if (Batch.Texture)
			RenderCommand::BindShaderResource(0, Batch.Texture, EShaderBindFlagBits::Pixel);

		RenderCommand::DrawIndexed(Batch.IndexCount, Batch.FirstIndex);
	}

	RenderCommand::UnbindShaderResources(0, 2, EShaderBindFlagBits::Pixel);
}
