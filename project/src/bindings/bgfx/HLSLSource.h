#pragma once

#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <SPIRV/GlslangToSpv.h>
#include <spirv_glsl.hpp>
#include <regex>
#include <stdexcept>
#include <unordered_set>

namespace lime
{
	namespace
	{
		std::string translateHLSL(EShLanguage stage, const char* source)
		{
			if (!source || !*source)
				throw std::runtime_error("HLSL shader source is empty.");

			struct GlslangScope
			{
				GlslangScope()
				{
					if (!glslang::InitializeProcess())
						throw std::runtime_error("Could not initialize glslang.");
				}

				~GlslangScope()
				{
					glslang::FinalizeProcess();
				}
			} glslangScope;

			glslang::TShader shader(stage);
			glslang::TProgram program;
			shader.setStrings(&source, 1);
			shader.setEntryPoint("main");
			shader.setSourceEntryPoint("main");
			shader.setAutoMapBindings(true);
			shader.setAutoMapLocations(true);
			shader.setEnvInput(glslang::EShSourceHlsl, stage, glslang::EShClientVulkan, 100);
			shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_0);
			shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_0);

			const auto messages = static_cast<EShMessages>(EShMsgReadHlsl | EShMsgVulkanRules | EShMsgSpvRules);
			if (!shader.parse(GetDefaultResources(), 100, false, messages))
				throw std::runtime_error(shader.getInfoLog());
			program.addShader(&shader);
			if (!program.link(messages) || !program.mapIO())
				throw std::runtime_error(program.getInfoLog());

			std::vector<uint32_t> words;
			glslang::GlslangToSpv(*program.getIntermediate(stage), words);
			spirv_cross::CompilerGLSL compiler(std::move(words));
			const auto resources = compiler.get_shader_resources();
			if (!resources.storage_buffers.empty() || !resources.storage_images.empty() || !resources.push_constant_buffers.empty())
				throw std::runtime_error("OpenFL shaders do not support HLSL storage buffers, storage images, or push constants.");

			// Preserve the HLSL interface member names for OpenFL's attribute and varying binding.
			auto nameInterface = [&](const auto& interface)
			{
				std::unordered_set<std::string> names;
				for (const auto& resource : interface)
				{
					std::string name = compiler.get_name(resource.id);
					const auto dot = name.find_last_of('.');
					if (dot != std::string::npos)
						name.erase(0, dot + 1);
					if (name.empty() || !names.insert(name).second)
						throw std::runtime_error("HLSL shader interface members must have unique names.");
					compiler.set_name(resource.id, name);
				}
			};
			nameInterface(resources.stage_inputs);
			if (stage == EShLangVertex)
				nameInterface(resources.stage_outputs);

			compiler.build_dummy_sampler_for_combined_images();
			compiler.build_combined_image_samplers();
			std::unordered_set<std::string> textureNames;
			for (const auto& sampler : compiler.get_combined_image_samplers())
			{
				const std::string name = compiler.get_name(sampler.image_id);
				if (name.empty() || !textureNames.insert(name).second)
					throw std::runtime_error("Each HLSL texture must use one sampler state in OpenFL shaders.");
				if (compiler.get_type_from_variable(sampler.image_id).image.dim != spv::Dim2D)
					throw std::runtime_error("OpenFL HLSL shaders support Texture2D samplers.");
				compiler.set_name(sampler.combined_id, name);
			}

			// GLSL 120 supplies attribute/varying and gl_FragData syntax for OpenFL's converter.
			auto options = compiler.get_common_options();
			options.version = 120;
			options.es = false;
			options.emit_uniform_buffer_as_plain_uniforms = true;
			compiler.set_common_options(options);

			struct UniformBlock
			{
				std::string typeName;
				std::string instance;
				std::vector<std::string> members;
			};
			std::vector<UniformBlock> blocks;
			std::unordered_set<std::string> uniformNames;
			for (const auto& resource : resources.uniform_buffers)
			{
				const auto& type = compiler.get_type(resource.base_type_id);
				UniformBlock block;
				const auto index = std::to_string(blocks.size());
				block.typeName = "LimeHlslUniformBlock" + index;
				block.instance = "limeHlslUniforms" + index;
				compiler.set_name(resource.base_type_id, block.typeName);
				compiler.set_name(resource.id, block.instance);
				for (uint32_t i = 0; i < type.member_types.size(); ++i)
				{
					const auto& member = compiler.get_type(type.member_types[i]);
					const auto name = compiler.get_member_name(resource.base_type_id, i);
					if (member.basetype == spirv_cross::SPIRType::Struct || name.empty() || !uniformNames.insert(name).second)
						throw std::runtime_error("HLSL constant buffers must have uniquely named, non-struct members.");
					block.members.push_back(name);
				}
				blocks.push_back(std::move(block));
			}

			std::string glsl = compiler.compile();
			for (const auto& block : blocks)
			{
				const std::regex definition("\\bstruct\\s+" + block.typeName + "\\s*\\{([^}]*)\\}\\s*;");
				const std::regex instance("\\buniform\\s+" + block.typeName + "\\s+" + block.instance + "\\s*;");
				std::smatch match;
				if (!std::regex_search(glsl, match, definition) || !std::regex_search(glsl, instance))
					throw std::runtime_error("Could not map HLSL constant-buffer members to OpenFL uniforms.");

				const auto declarations = std::regex_replace(match[1].str(), std::regex("(^|;)\\s*(?=\\w)"), "$1\nuniform ");
				glsl = std::regex_replace(glsl, definition, "");
				glsl = std::regex_replace(glsl, instance, declarations);
				for (const auto& name : block.members)
					glsl = std::regex_replace(glsl, std::regex("\\b" + block.instance + "\\." + name + "\\b"), name);
			}
			return glsl;
		}
	}
}
