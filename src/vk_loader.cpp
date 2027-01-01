
#include "fastgltf/types.hpp"
#include "fastgltf/util.hpp"
#include "fmt/core.h"
#include "fmt/os.h"
#include "iostream"
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <sys/types.h>
#include <utility>
#include <vector>
#include <vk_loader.h>
#include <vulkan/vulkan_core.h>

#include "glm/gtx/quaternion.hpp"
#include "vk_engine.h"
#include "vk_initializers.h"
#include "vk_types.h"

#include "fastgltf/core.hpp"
#include "fastgltf/glm_element_traits.hpp"
#include "fastgltf/tools.hpp"

VkFilter extract_filter(fastgltf::Filter filter) {
  switch (filter) {
  case fastgltf::Filter::Nearest:
  case fastgltf::Filter::NearestMipMapLinear:
  case fastgltf::Filter::NearestMipMapNearest:
    return VK_FILTER_NEAREST;
  case fastgltf::Filter::Linear:
  case fastgltf::Filter::LinearMipMapLinear:
  case fastgltf::Filter::LinearMipMapNearest:
  default:
    return VK_FILTER_LINEAR;
  }
}

VkSamplerMipmapMode extractMipMapMode(fastgltf::Filter filter) {
  switch (filter) {
  case fastgltf::Filter::LinearMipMapNearest:
  case fastgltf::Filter::NearestMipMapNearest:
    return VK_SAMPLER_MIPMAP_MODE_NEAREST;
  case fastgltf::Filter::LinearMipMapLinear:
  case fastgltf::Filter::NearestMipMapLinear:
  default:
    return VK_SAMPLER_MIPMAP_MODE_LINEAR;
  }
}

std::optional<std::shared_ptr<LoadedGLTF>>
loadGltf(VulkanEngine *engine, std::filesystem::path filePath) {

  fmt::println("loading GLTF at : {}", filePath.string());

  if (!std::filesystem::exists(filePath)) {
    fmt::println("File does not exist: {}", filePath.string());
    return {};
  }

  if (!std::filesystem::is_regular_file(filePath)) {
    fmt::println("Not a regular file: {}", filePath.string());
    return {};
  }

  std::shared_ptr<LoadedGLTF> scene = std::make_shared<LoadedGLTF>();

  scene->creator = engine;
  LoadedGLTF &file = *scene.get();

  fastgltf::Asset gltf;
  fastgltf::Parser parser{};

  fastgltf::GltfDataBuffer data;
  data = *fastgltf::GltfDataBuffer::FromPath(filePath);

  constexpr auto opts = fastgltf::Options::LoadExternalBuffers;
  // auto type = fastgltf::determineGltfFileType(data);
  auto load = parser.loadGltf(data, filePath.parent_path());

  if (load) {
    gltf = std::move(load.get());
  } else {
    fmt::println(stderr, "failed to load GLTF\t:\t{}",
                 fastgltf::to_underlying(load.error()));
    return {};
  }

  std::vector<DescriptorAllocatorGrowable::PoolSizeRatio> sizes = {
      {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 3},
      {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 3},
      {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3},
  };

  file.descriptorPool.init(engine->_device, gltf.materials.size(), sizes);

  for (fastgltf::Sampler &sampler : gltf.samplers) {
    VkSamplerCreateInfo sampl{};
    sampl.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampl.pNext = nullptr;
    sampl.maxLod = VK_LOD_CLAMP_NONE;
    sampl.minLod = 0;

    sampl.magFilter =
        extract_filter(sampler.magFilter.value_or(fastgltf::Filter::Nearest));
    sampl.minFilter =
        extract_filter(sampler.minFilter.value_or(fastgltf::Filter::Nearest));

    sampl.mipmapMode = extractMipMapMode(
        sampler.minFilter.value_or(fastgltf::Filter::Nearest));

    VkSampler newSampler;
    VK_CHECK(vkCreateSampler(engine->_device, &sampl, nullptr, &newSampler));

    file.samplers.push_back(newSampler);
  }

  std::vector<std::shared_ptr<MeshAsset>> meshes;
  std::vector<std::shared_ptr<Node>> nodes;
  std::vector<AllocatedImage> images;
  std::vector<std::shared_ptr<GLTFMaterial>> materials;

  for (fastgltf::Image &image : gltf.images) {
    std::optional<AllocatedImage> img = load_image(engine, gltf, image);

    if (img.has_value()) {
      images.push_back(*img);
      file.images[image.name.c_str()] = *img;
    } else {
      images.push_back(engine->_errorCheckerboardImage);
      std::cerr << "GLTF Failed to load texture : " << image.name << std::endl;
    }
  }

  file.materialDataBuffer = engine->create_buffer(
      sizeof(GLTFMetallic_Roughness::MaterialConstants) * gltf.materials.size(),
      VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VMA_MEMORY_USAGE_CPU_TO_GPU);
  int data_index = 0;
  GLTFMetallic_Roughness::MaterialConstants *matconsts =
      (GLTFMetallic_Roughness::MaterialConstants *)
          file.materialDataBuffer.info.pMappedData;

  for (fastgltf::Material &mat : gltf.materials) {
    std::shared_ptr<GLTFMaterial> newMat = std::make_shared<GLTFMaterial>();
    materials.push_back(newMat);
    file.materials[mat.name.c_str()] = newMat;

    GLTFMetallic_Roughness::MaterialConstants consts;
    consts.colorFactors.x = mat.pbrData.baseColorFactor[0];
    consts.colorFactors.y = mat.pbrData.baseColorFactor[1];
    consts.colorFactors.z = mat.pbrData.baseColorFactor[2];
    consts.colorFactors.a = mat.pbrData.baseColorFactor[3];

    consts.metal_rough_factor.x = mat.pbrData.metallicFactor;
    consts.metal_rough_factor.y = mat.pbrData.roughnessFactor;

    matconsts[data_index] = consts;

    MaterialPass passType = MaterialPass::MainColor;
    if (mat.alphaMode == fastgltf::AlphaMode::Blend) {
      passType = MaterialPass::Transparent;
    }

    GLTFMetallic_Roughness::MaterialResources matRes;
    matRes.colorImage = engine->_whiteImage;
    matRes.colorSampler = engine->_defaultSamplerLinear;
    matRes.metalRoughImage = engine->_whiteImage;
    matRes.metalRoughSampler = engine->_defaultSamplerLinear;

    matRes.dataBuffer = file.materialDataBuffer.buffer;
    matRes.dataBufferOffset =
        data_index * sizeof(GLTFMetallic_Roughness::MaterialConstants);

    if (mat.pbrData.baseColorTexture.has_value()) {
      size_t img =
          gltf.textures[mat.pbrData.baseColorTexture.value().textureIndex]
              .imageIndex.value();
      size_t sampler =
          gltf.textures[mat.pbrData.baseColorTexture.value().textureIndex]
              .samplerIndex.value();

      matRes.colorImage = images[img];
      matRes.colorSampler = file.samplers[sampler];
    }

    newMat->data = engine->metalRoughMaterial.write_material(
        engine->_device, passType, matRes, file.descriptorPool);

    data_index++;
  }

  std::vector<uint32_t> indices;
  std::vector<Vertex> vertices;

  for (fastgltf::Mesh &mesh : gltf.meshes) {
    std::shared_ptr<MeshAsset> newmesh = std::make_shared<MeshAsset>();
    meshes.push_back(newmesh);
    file.meshes[mesh.name.c_str()] = newmesh;
    newmesh->name = mesh.name;

    indices.clear();
    vertices.clear();

    for (auto &&p : mesh.primitives) {
      GeoSurface newSurface;
      newSurface.startIndex = (uint32_t)indices.size();
      newSurface.count =
          (uint32_t)gltf.accessors[p.indicesAccessor.value()].count;

      size_t initial_vtx = vertices.size();

      // load indexes
      {
        fastgltf::Accessor &indexaccessor =
            gltf.accessors[p.indicesAccessor.value()];
        indices.reserve(indices.size() + indexaccessor.count);

        fastgltf::iterateAccessor<std::uint32_t>(
            gltf, indexaccessor,
            [&](std::uint32_t idx) { indices.push_back(idx + initial_vtx); });
      }

      // load positions
      {
        fastgltf::Accessor &posAccessor =
            gltf.accessors[p.findAttribute("POSITION")->accessorIndex];
        vertices.resize(vertices.size() + posAccessor.count);

        fastgltf::iterateAccessorWithIndex<glm::vec3>(
            gltf, posAccessor, [&](glm::vec3 v, size_t index) {
              Vertex newvtx;
              newvtx.position = v;
              newvtx.normal = {1, 0, 0};
              newvtx.color = glm::vec4{1.f};
              newvtx.uv_x = 0;
              newvtx.uv_y = 0;
              vertices[initial_vtx + index] = newvtx;
            });
      }

      // load normals
      auto normals = p.findAttribute("NORMAL");
      if (normals != p.attributes.end()) {

        fastgltf::iterateAccessorWithIndex<glm::vec3>(
            gltf, gltf.accessors[(*normals).accessorIndex],
            [&](glm::vec3 v, size_t index) {
              vertices[initial_vtx + index].normal = v;
            });
      }

      // load UVs
      auto uv = p.findAttribute("TEXCOORD_0");
      if (uv != p.attributes.end()) {

        fastgltf::iterateAccessorWithIndex<glm::vec2>(
            gltf, gltf.accessors[(*uv).accessorIndex],
            [&](glm::vec2 v, size_t index) {
              vertices[initial_vtx + index].uv_x = v.x;
              vertices[initial_vtx + index].uv_y = v.y;
            });
      }

      // load colors
      auto colors = p.findAttribute("COLOR_0");
      if (colors != p.attributes.end()) {

        fastgltf::iterateAccessorWithIndex<glm::vec4>(
            gltf, gltf.accessors[(*colors).accessorIndex],
            [&](glm::vec4 v, size_t index) {
              vertices[initial_vtx + index].color = v;
            });
      }

      if (p.materialIndex.has_value()) {
        newSurface.material = materials[p.materialIndex.value()];
      } else {
        newSurface.material = materials[0];
      }

      glm::vec3 minpos = vertices[initial_vtx].position;
      glm::vec3 maxpos = vertices[initial_vtx].position;
      for (int i = initial_vtx; i < vertices.size(); i++) {
        minpos = glm::min(minpos, vertices[i].position);
        maxpos = glm::max(maxpos, vertices[i].position);
      }
      // calculate origin and extents from the min/max, use extent lenght for
      // radius
      newSurface.bounds.origin = (maxpos + minpos) / 2.f;
      newSurface.bounds.extents = (maxpos - minpos) / 2.f;
      newSurface.bounds.sphereRadius = glm::length(newSurface.bounds.extents);

      newmesh->surfaces.push_back(newSurface);
    }

    newmesh->buffers = engine->uploadMesh(indices, vertices);
  }

  for (fastgltf::Node &node : gltf.nodes) {
    std::shared_ptr<Node> newNode;

    // find if the node has a mesh, and if it does hook it to the mesh pointer
    // and allocate it with the meshnode class
    if (node.meshIndex.has_value()) {
      newNode = std::make_shared<MeshNode>();
      static_cast<MeshNode *>(newNode.get())->mesh = meshes[*node.meshIndex];
    } else {
      newNode = std::make_shared<Node>();
    }

    nodes.push_back(newNode);
    file.nodes[node.name.c_str()];

    std::visit(
        fastgltf::visitor{
            [&](fastgltf::math::fmat4x4 matrix) {
              memcpy(&newNode->localTransform, matrix.data(), sizeof(matrix));
            },
            [&](fastgltf::TRS transform) {
              glm::vec3 tl(transform.translation[0], transform.translation[1],
                           transform.translation[2]);
              glm::quat rot(transform.rotation[3], transform.rotation[0],
                            transform.rotation[1], transform.rotation[2]);
              glm::vec3 sc(transform.scale[0], transform.scale[1],
                           transform.scale[2]);

              glm::mat4 tm = glm::translate(glm::mat4(1.f), tl);
              glm::mat4 rm = glm::toMat4(rot);
              glm::mat4 sm = glm::scale(glm::mat4(1.f), sc);

              newNode->localTransform = tm * rm * sm;
            }},
        node.transform);
  }
  // run loop again to setup transform hierarchy
  for (int i = 0; i < gltf.nodes.size(); i++) {
    fastgltf::Node &node = gltf.nodes[i];
    std::shared_ptr<Node> &sceneNode = nodes[i];

    for (auto &c : node.children) {
      sceneNode->children.push_back(nodes[c]);
      nodes[c]->parent = sceneNode;
    }
  }

  // find the top nodes, with no parents
  for (auto &node : nodes) {
    if (node->parent.lock() == nullptr) {
      file.topNodes.push_back(node);
      node->refreshTransform(glm::mat4{1.f});
    }
  }

  return scene;
}

std::optional<std::vector<std::shared_ptr<MeshAsset>>>
loadGltfMeshes(VulkanEngine *engine, std::filesystem::path filePath) {
  fmt::println("loading GLTF at : {}", filePath.string());

  if (!std::filesystem::exists(filePath)) {
    fmt::println("File does not exist: {}", filePath.string());
    return {};
  }

  if (!std::filesystem::is_regular_file(filePath)) {
    fmt::println("Not a regular file: {}", filePath.string());
    return {};
  }

  fastgltf::GltfDataBuffer data;
  // data.FromPath(filePath); 😭😭😭
  data = *fastgltf::GltfDataBuffer::FromPath(filePath);

  constexpr auto opts = fastgltf::Options::LoadExternalBuffers;

  fastgltf::Asset gltf;
  fastgltf::Parser parser{};

  auto load = parser.loadGltfBinary(data, filePath.parent_path(), opts);

  if (load) {
    gltf = std::move(load.get());
  } else {
    fmt::println(stderr, "failed to load GLTF\t:\t{}",
                 fastgltf::to_underlying(load.error()));
    return {};
  }

  std::vector<std::shared_ptr<MeshAsset>> meshes;

  std::vector<uint32_t> indices;
  std::vector<Vertex> vertices;

  for (fastgltf::Mesh &mesh : gltf.meshes) {
    MeshAsset newMesh;
    newMesh.name = mesh.name;

    indices.clear();
    vertices.clear();

    for (auto &&p : mesh.primitives) {
      GeoSurface newSurface;

      newSurface.startIndex = (uint32_t)indices.size();
      newSurface.count =
          (uint32_t)gltf.accessors[p.indicesAccessor.value()].count;

      size_t initial_vtx = vertices.size();

      // load indices
      {
        fastgltf::Accessor &indicesAccessor =
            gltf.accessors[p.indicesAccessor.value()];
        indices.reserve(indices.size() + indicesAccessor.count);
        fastgltf::iterateAccessor<uint32_t>(
            gltf, indicesAccessor,
            [&](uint32_t idx) { indices.push_back(idx + initial_vtx); });
      }

      // load vertex positions
      {
        fastgltf::Accessor &posAccessor =
            gltf.accessors[p.findAttribute("POSITION")->accessorIndex];
        vertices.resize(vertices.size() + posAccessor.count);

        fastgltf::iterateAccessorWithIndex<glm::vec3>(
            gltf, posAccessor, [&](glm::vec3 v, size_t index) {
              Vertex newvtx;
              newvtx.position = v;
              newvtx.normal = {1, 0, 0};
              newvtx.color = glm::vec4{1.f};
              newvtx.uv_x = 0;
              newvtx.uv_y = 0;
              vertices[initial_vtx + index] = newvtx;
            });
      }

      // load vertex normals
      auto normals = p.findAttribute("NORMAL");
      if (normals != p.attributes.end()) {

        fastgltf::iterateAccessorWithIndex<glm::vec3>(
            gltf, gltf.accessors[(*normals).accessorIndex],
            [&](glm::vec3 v, size_t index) {
              vertices[initial_vtx + index].normal = v;
            });
      }

      // load UVs
      auto uv = p.findAttribute("TEXCOORD_0");
      if (uv != p.attributes.end()) {

        fastgltf::iterateAccessorWithIndex<glm::vec2>(
            gltf, gltf.accessors[(*uv).accessorIndex],
            [&](glm::vec2 v, size_t index) {
              vertices[initial_vtx + index].uv_x = v.x;
              vertices[initial_vtx + index].uv_y = v.y;
            });
      }

      // load vertex colors
      auto colors = p.findAttribute("COLOR_0");
      if (colors != p.attributes.end()) {

        fastgltf::iterateAccessorWithIndex<glm::vec4>(
            gltf, gltf.accessors[(*colors).accessorIndex],
            [&](glm::vec4 v, size_t index) {
              vertices[initial_vtx + index].color = v;
            });
      }

      glm::vec3 minpos = vertices[initial_vtx].position;
      glm::vec3 maxpos = vertices[initial_vtx].position;
      for (int i = initial_vtx; i < vertices.size(); i++) {
        minpos = glm::min(minpos, vertices[i].position);
        maxpos = glm::max(maxpos, vertices[i].position);
      }
      // calculate origin and extents from the min/max, use extent lenght for
      // radius
      newSurface.bounds.origin = (maxpos + minpos) / 2.f;
      newSurface.bounds.extents = (maxpos - minpos) / 2.f;
      newSurface.bounds.sphereRadius = glm::length(newSurface.bounds.extents);

      newMesh.surfaces.push_back(newSurface);
    }

    constexpr bool OverrideColors = false;
    if (OverrideColors) {
      for (Vertex &vtx : vertices) {
        vtx.color = glm::vec4(vtx.normal, 1.f);
      }
    }

    newMesh.buffers = engine->uploadMesh(indices, vertices);
    meshes.emplace_back(std::make_shared<MeshAsset>(std::move(newMesh)));
  }

  return meshes;
}

std::optional<AllocatedImage> load_image(VulkanEngine *engine,
                                         fastgltf::Asset &asset,
                                         fastgltf::Image &image) {
  AllocatedImage newImage{};

  int width, height, nrChannels;

  std::visit(
      fastgltf::visitor{
          [](auto &arg) {},
          [&](fastgltf::sources::URI &filePath) {
            assert(filePath.fileByteOffset ==
                   0); // We don't support offsets with stbi.
            assert(filePath.uri.isLocalPath()); // We're only capable of loading
                                                // local files.

            const std::string path(filePath.uri.path().begin(),
                                   filePath.uri.path().end()); // Thanks C++.
            unsigned char *data =
                stbi_load(path.c_str(), &width, &height, &nrChannels, 4);
            if (data) {
              VkExtent3D imagesize;
              imagesize.width = width;
              imagesize.height = height;
              imagesize.depth = 1;

              newImage = engine->create_image(
                  data, imagesize, VK_FORMAT_R8G8B8A8_UNORM,
                  VK_IMAGE_USAGE_SAMPLED_BIT, false);

              stbi_image_free(data);
            }
          },
          [&](fastgltf::sources::Vector &vector) {
            unsigned char *data =
                stbi_load_from_memory((const stbi_uc *)(vector.bytes.data()),
                                      static_cast<int>(vector.bytes.size()),
                                      &width, &height, &nrChannels, 4);
            if (data) {
              VkExtent3D imagesize;
              imagesize.width = width;
              imagesize.height = height;
              imagesize.depth = 1;

              newImage = engine->create_image(
                  data, imagesize, VK_FORMAT_R8G8B8A8_UNORM,
                  VK_IMAGE_USAGE_SAMPLED_BIT, false);

              stbi_image_free(data);
            }
          },
          [&](fastgltf::sources::BufferView &view) {
            auto &bufferView = asset.bufferViews[view.bufferViewIndex];
            auto &buffer = asset.buffers[bufferView.bufferIndex];

            std::visit(fastgltf::visitor{
                           // We only care about VectorWithMime here, because we
                           // specify LoadExternalBuffers, meaning all buffers
                           // are already loaded into a vector.
                           [](auto &arg) {},
                           [&](fastgltf::sources::Vector &vector) {
                             unsigned char *data = stbi_load_from_memory(
                                 (const stbi_uc *)vector.bytes.data() +
                                     bufferView.byteOffset,
                                 static_cast<int>(bufferView.byteLength),
                                 &width, &height, &nrChannels, 4);
                             if (data) {
                               VkExtent3D imagesize;
                               imagesize.width = width;
                               imagesize.height = height;
                               imagesize.depth = 1;

                               newImage = engine->create_image(
                                   data, imagesize, VK_FORMAT_R8G8B8A8_UNORM,
                                   VK_IMAGE_USAGE_SAMPLED_BIT, false);

                               stbi_image_free(data);
                             }
                           },
                           [&](fastgltf::sources::ByteView &view) {
                             unsigned char *data = stbi_load_from_memory(
                                 (const stbi_uc *)view.bytes.data() +
                                     bufferView.byteOffset,
                                 static_cast<int>(bufferView.byteLength),
                                 &width, &height, &nrChannels, 4);
                             if (data) {
                               VkExtent3D imagesize;
                               imagesize.width = width;
                               imagesize.height = height;
                               imagesize.depth = 1;

                               newImage = engine->create_image(
                                   data, imagesize, VK_FORMAT_R8G8B8A8_UNORM,
                                   VK_IMAGE_USAGE_SAMPLED_BIT, false);

                               stbi_image_free(data);
                             }
                           },
                           [&](fastgltf::sources::Array &ar) {
                             unsigned char *data = stbi_load_from_memory(
                                 (const stbi_uc *)ar.bytes.data() +
                                     bufferView.byteOffset,
                                 static_cast<int>(bufferView.byteLength),
                                 &width, &height, &nrChannels, 4);
                             if (data) {
                               VkExtent3D imagesize;
                               imagesize.width = width;
                               imagesize.height = height;
                               imagesize.depth = 1;

                               newImage = engine->create_image(
                                   data, imagesize, VK_FORMAT_R8G8B8A8_UNORM,
                                   VK_IMAGE_USAGE_SAMPLED_BIT, false);

                               stbi_image_free(data);
                             }
                           },

                       },
                       buffer.data);
          },
          [&](fastgltf::sources::ByteView &view) {
            unsigned char *data =
                stbi_load_from_memory((const stbi_uc *)view.bytes.data(),
                                      static_cast<int>(view.bytes.size()),
                                      &width, &height, &nrChannels, 4);
            if (data) {
              VkExtent3D imagesize;
              imagesize.width = width;
              imagesize.height = height;
              imagesize.depth = 1;

              newImage = engine->create_image(
                  data, imagesize, VK_FORMAT_R8G8B8A8_UNORM,
                  VK_IMAGE_USAGE_SAMPLED_BIT, false);

              stbi_image_free(data);
            }
          },
          [&](fastgltf::sources::Array &ar) {
            unsigned char *data =
                stbi_load_from_memory((const stbi_uc *)(ar.bytes.data()),
                                      static_cast<int>(ar.bytes.size()), &width,
                                      &height, &nrChannels, 4);
            if (data) {
              VkExtent3D imagesize;
              imagesize.width = width;
              imagesize.height = height;
              imagesize.depth = 1;

              newImage = engine->create_image(
                  data, imagesize, VK_FORMAT_R8G8B8A8_UNORM,
                  VK_IMAGE_USAGE_SAMPLED_BIT, false);

              stbi_image_free(data);
            }
          },
      },
      image.data);

  // if any of the attempts to load the data failed, we havent written the image
  // so handle is null
  if (newImage.image == VK_NULL_HANDLE) {
    return {};
  } else {
    return newImage;
  }
}

void LoadedGLTF::Draw(const glm::mat4 &topMatrix, DrawContext &ctx) {
  for (auto n : topNodes) {
    n->Draw(topMatrix, ctx);
  }
}

void LoadedGLTF::clearAll() {
  VkDevice dv = creator->_device;

  descriptorPool.destroy_pools(dv);
  creator->destroy_buffer(materialDataBuffer);

  for (auto &[k, v] : meshes) {

    creator->destroy_buffer(v->buffers.indexBuffer);
    creator->destroy_buffer(v->buffers.vertexBuffer);
  }

  for (auto &[k, v] : images) {

    if (v.image == creator->_errorCheckerboardImage.image) {
      // dont destroy the default images
      continue;
    }
    creator->destroy_image(v);
  }

  for (auto &sampler : samplers) {
    vkDestroySampler(dv, sampler, nullptr);
  }
}
