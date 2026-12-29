#pragma once

// The game's meshes, as the renderer has them.
namespace Mesh
{
	namespace W = REX::W32;

	using TriShape = RE::BSGraphics::TriShape;
	using Partition = RE::NiSkinPartition::Partition;
	static_assert(sizeof(RE::SimpleArray<Partition>) == sizeof(void*));  // (the count sits right before the list)

	// a 16 bit float
	inline float Half(const std::uint8_t* a_at)
	{
		std::uint16_t bits;
		std::memcpy(&bits, a_at, 2);
		const int   exponent = (bits >> 10) & 0x1F;
		const float fraction = static_cast<float>(bits & 0x3FF) / 1024.0f;
		const float value = exponent == 0 ? std::ldexp(fraction, -14) : std::ldexp(1.0f + fraction, exponent - 15);
		return bits & 0x8000 ? -value : value;
	}

	// bytes from one vertex to the next
	inline std::size_t Stride(const RE::BSGraphics::VertexDesc& a_desc) { return (std::bit_cast<std::uint64_t>(a_desc) & 0xF) * 4; }

	inline W::ID3D11Buffer* MakeBuffer(const void* a_data, std::size_t a_bytes, std::uint32_t a_bind)
	{
		const auto renderer = RE::BSGraphics::Renderer::GetSingleton();
		const auto device = renderer ? renderer->GetRuntimeData().forwarder : nullptr;
		if (!device) {
			return nullptr;
		}
		W::D3D11_BUFFER_DESC desc{};
		desc.byteWidth = static_cast<std::uint32_t>(a_bytes);
		desc.usage = W::D3D11_USAGE_DEFAULT;
		desc.bindFlags = a_bind;
		W::D3D11_SUBRESOURCE_DATA data{};
		data.sysMem = a_data;
		W::ID3D11Buffer* buffer = nullptr;
		return device->CreateBuffer(&desc, &data, &buffer) >= 0 ? buffer : nullptr;
	}

	inline void FreeShape(TriShape*& a_shape)
	{
		if (a_shape) {
			if (a_shape->vertexBuffer) {
				a_shape->vertexBuffer->Release();
			}
			if (a_shape->indexBuffer) {
				a_shape->indexBuffer->Release();
			}
			RE::free(a_shape);
			a_shape = nullptr;
		}
	}

	// a skin partition of ours (the game's destructor must not find our lists)
	inline void FreePartition(RE::NiPointer<RE::NiSkinPartition>& a_partition)
	{
		if (auto* const ours = a_partition.get()) {
			ours->numPartitions = 0;
			std::memset(static_cast<void*>(&ours->partitions), 0, sizeof(ours->partitions));
			a_partition.reset();
		}
	}
}
