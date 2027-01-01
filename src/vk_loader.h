#pragma once
#include "fastgltf/types.hpp"
#include "glm/ext/vector_float3.hpp"
#include "vk_descriptors.h"
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include <vk_types.h>

struct GLTFMaterial {
  MaterialInstance data;
};

struct GeoSurface {
  uint32_t startIndex;
  uint32_t count;
  Bounds bounds;
  std::shared_ptr<GLTFMaterial> material;
};

struct MeshAsset {
  std::string name;
  std::vector<GeoSurface> surfaces;
  GPUMeshBuffers buffers;
};

struct DrawContext {
  std::vector<RenderObject> OpaqueSurfaces;
  std::vector<RenderObject> TransparentSurfaces;
};

class IRenderable {
  virtual void Draw(const glm::mat4 &topMat, DrawContext &ctx) = 0;
};

struct Node : public IRenderable {
  std::weak_ptr<Node> parent;
  // TODO: switch to right child + first child rather than vector, also measure
  // per difference
  std::vector<std::shared_ptr<Node>> children;

  glm::mat4 localTransform;
  glm::mat4 worldTransform;

  void refreshTransform(const glm::mat4 &parentMat) {
    worldTransform = parentMat * localTransform;
    for (auto &c : children) {
      c->refreshTransform(worldTransform);
    }
  }

  virtual void Draw(const glm::mat4 &topMat, DrawContext &ctx) {
    for (auto &c : children) {
      c->Draw(topMat, ctx);
    }
  }
};

class VulkanEngine;

// Storage for all the data on a given GLTF file
struct LoadedGLTF : public IRenderable {
  std::unordered_map<std::string, std::shared_ptr<MeshAsset>> meshes;
  std::unordered_map<std::string, std::shared_ptr<Node>> nodes;
  std::unordered_map<std::string, AllocatedImage> images;
  std::unordered_map<std::string, std::shared_ptr<GLTFMaterial>> materials;

  std::vector<std::shared_ptr<Node>> topNodes;

  std::vector<VkSampler> samplers;

  DescriptorAllocatorGrowable descriptorPool;
  AllocatedBuffer materialDataBuffer;

  VulkanEngine *creator;

  ~LoadedGLTF() { clearAll(); };

  virtual void Draw(const glm::mat4 &topMatrix, DrawContext &ctx) override;

private:
  void clearAll();
};

std::optional<std::vector<std::shared_ptr<MeshAsset>>>
loadGltfMeshes(VulkanEngine *engine, std::filesystem::path filePath);
std::optional<std::shared_ptr<LoadedGLTF>>
loadGltf(VulkanEngine *engine, std::filesystem::path filePath);
std::optional<AllocatedImage> load_image(VulkanEngine *engine,
                                         fastgltf::Asset &asset,
                                         fastgltf::Image &image);
