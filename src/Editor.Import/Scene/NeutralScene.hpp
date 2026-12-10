#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Filesystem;
import std;
#endif

namespace hg::editor::import {
	/**
	 * Plain data in metres, radians and engine axes.
	 */

	using PartKey = String;

	inline constexpr u32 noIndex = ~0u;
	inline constexpr u32 noParent = noIndex;

	enum class Axis : u8 {
		eX,
		eY,
		eZ
	};

	enum class Attribute : u8 {
		ePosition,
		eNormal,
		eTangent,
		eUv0,
		eUv1,
		eUv2,
		eUv3,
		eColour0,
		eJoints0,
		eJoints1,
		eWeights0,
		eWeights1
	};

	/**
	 * Joints carry `u16` data, everything else `f32`.
	 */
	struct Stream {
		u8 components;
		Variant<Vector<f32>, Vector<u16>> data;
	};

	struct MorphTarget {
		String name;
		DenseMap<Attribute, Stream> streams;
	};

	struct Node {
		PartKey key;
		String name;
		u32 parent = noParent;
		math::vec3 translation { 0.F };
		math::quaternion rotation = math::quaternion::make_identity();
		math::vec3 scale { 1.F };
		u32 mesh = noIndex;
		u32 skin = noIndex;
		u32 camera = noIndex;
		u32 light = noIndex;
	};

	struct Mesh {
		struct Primitive {
			DenseMap<Attribute, Stream> streams;
			Vector<u32> indices;
			/** `noIndex`: the source names no material. */
			u32 materialSlot = noIndex;
			Vector<MorphTarget> morphs;
			/** Corner count per polygon, indexing `indices`; empty means plain triangles. Cleared by `Triangulate`. */
			Vector<u32> faceSizes;
		};

		PartKey key;
		String name;
		Vector<Primitive> primitives;
		/** Folded `UCX_` meshes; kept but not written (physics seam). */
		Vector<Vector<Primitive>> collision;
		/** Folded `_LOD<n>` meshes by level. */
		DenseMap<u32, Vector<Primitive>> lods;
	};

	struct Skin {
		PartKey key;
		String name;
		Vector<u32> joints;
		Vector<math::mat4> inverseBind;
	};

	enum class AnimationPath : u8 {
		eTranslation,
		eRotation,
		eScale,
		eMorphWeights
	};

	enum class Interpolation : u8 {
		eStep,
		eLinear,
		eCubic
	};

	struct AnimationChannel {
		u32 node = noIndex;
		AnimationPath path = AnimationPath::eTranslation;
		Interpolation interpolation = Interpolation::eLinear;
		Vector<f32> times;
		Vector<f32> values;
	};

	struct Animation {
		PartKey key;
		String name;
		Vector<AnimationChannel> channels;
	};

	enum class MaterialModel : u8 {
		eMetalRough,
		eSpecGloss
	};

	struct TextureSlot {
		u32 image = noIndex;
		u32 uvSet = 0;
		math::vec2 offset { 0.F };
		math::vec2 scale { 1.F };
		f32 rotation = 0.F;
	};

	enum class AlphaMode : u8 {
		eOpaque,
		eMask,
		eBlend
	};

	struct Material {
		PartKey key;
		String name;
		MaterialModel model = MaterialModel::eMetalRough;
		math::vec4 baseColour { 1.F };
		math::vec3 emissive { 0.F };
		f32 metallic = 1.F;
		f32 roughness = 1.F;
		/** `eSpecGloss` only. */
		math::vec3 specular { 1.F };
		f32 glossiness = 1.F;
		AlphaMode alphaMode = AlphaMode::eOpaque;
		f32 alphaCutoff = 0.5F;
		f32 normalScale = 1.F;
		f32 occlusionStrength = 1.F;
		/** Slot name (`albedo`, `normal`, `arm`, ...) to texture. */
		DenseMap<String, TextureSlot> textures;
	};

	enum class ImageUsage : u8 {
		eUnknown,
		eColour,
		eData,
		eNormal,
		eCube
	};

	/** Pixel size of one decoded face of a cube image. */
	struct ImageFace {
		u32 width = 0;
		u32 height = 0;
	};

	struct Image {
		PartKey key;
		String name;
		/** A file in the `SourceSet` (project-relative), or empty when the bytes are embedded. */
		Utf8String file;
		Vector<_::byte> embedded;
		ImageUsage usage = ImageUsage::eUnknown;
		/** shortcut: dimension-only faces, add per-face sources when a cube translator lands */
		/** `eCube` only: one entry per face, a valid cube has six square, equal faces. */
		Vector<ImageFace> faces;
	};

	struct Camera {
		PartKey key;
		String name;
	};

	struct Light {
		PartKey key;
		String name;
	};

	struct NeutralScene {
		/** Files actually read, project-relative. */
		Vector<fs::Path> dependencies;
		Vector<Node> nodes;
		Vector<Mesh> meshes;
		Vector<Skin> skins;
		Vector<Animation> animations;
		Vector<Material> materials;
		Vector<Image> images;
		Vector<Camera> cameras;
		Vector<Light> lights;
	};
}
