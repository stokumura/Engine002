#include <glad/gl.h>
#include <GLFW/glfw3.h>

#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <assimp/Importer.hpp>
#include <stb/stb_image.h>

#include <cmath>
#include <cstdio>
#include <glm/ext/matrix_transform.hpp>
#include <glm/ext/quaternion_trigonometric.hpp>
#include <glm/geometric.hpp>
#include <glm/glm.hpp>
#include <filesystem>
#include <iostream>
#include <random>
#include <string>

#include "Engine/Engine.h"
#include "Utils/Utils.h"

const unsigned int samples {4};
const unsigned int WIDTH{800};
const unsigned int HEIGHT{600};
unsigned int currentWidth{WIDTH};
unsigned int currentHeight{HEIGHT};

void FramebufferSizeCallback(GLFWwindow* window, int width, int height);
void CursorCallback(GLFWwindow* window, double xposIn, double yposIn);
void ScrollCallback(GLFWwindow* window, double xoffset, double yoffset);
void ProcessInput(GLFWwindow* window);
void GLAPIENTRY glDebugCallback(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length, const GLchar *message, const void *userParam) {
    if(severity == GL_DEBUG_SEVERITY_NOTIFICATION) return;
    fprintf(stderr, "[GL %s] type=0x%x id=%u severity=0x%x: %s\n", type == GL_DEBUG_TYPE_ERROR ? "ERROR" : "DEBUG", type, id, severity, message);
}

Camera camera;

float deltaTime{0.0f};
float lastTime{0.0f};

float lastCursorX{WIDTH / 2.0f};
float lastCursorY{HEIGHT / 2.0f};
bool firstCursorClick{true};
bool cursorInGame{false};

RenderTexture ssao;
RenderTexture blur;
GBuffer gBuffer;
EmptyTexture computeOutput;

int main(void) {
  if (!glfwInit()) {
    std::cerr << "Failed to initialize GLFW" << std::endl;
    return -1;
  }

  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
  glfwWindowHint(GLFW_SAMPLES, samples);
#if defined(DEBUG)
  glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
#endif

  GLFWwindow* window = glfwCreateWindow(currentWidth, currentHeight, "Hello World", nullptr, nullptr);
  if (!window) {
    std::cerr << "Failed to create GLFW Window" << std::endl;
    glfwTerminate();
    return -1;
  }

  glfwMakeContextCurrent(window);
  glfwSetFramebufferSizeCallback(window, FramebufferSizeCallback);
  glfwSetCursorPosCallback(window, CursorCallback);
  glfwSetScrollCallback(window, ScrollCallback);
  glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);

  if (!gladLoadGL((GLADloadfunc)glfwGetProcAddress)) {
    std::cerr << "Failed to initialize GLAD" << std::endl;
    return -1;
  }

  GLint flags;
  glGetIntegerv(GL_CONTEXT_FLAGS, &flags);
  if(flags & GL_CONTEXT_FLAG_DEBUG_BIT) {
      glEnable(GL_DEBUG_OUTPUT);
      glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
      glDebugMessageCallback(glDebugCallback, nullptr);
      glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DONT_CARE, 0, nullptr, GL_TRUE);
  }

  {
      //GENERATE SAMPLE KERNEL
      std::uniform_real_distribution<float> randomFloats(0.0f, 1.0f);
      std::default_random_engine generator;
      std::vector<glm::vec3> ssaoKernel;
      for(unsigned int i = 0; i < 64; i++) {
          glm::vec3 sample(randomFloats(generator) * 2.0f - 1.0f, randomFloats(generator) * 2.0f - 1.0f, randomFloats(generator));
          sample = glm::normalize(sample);
          sample *= randomFloats(generator);
          float scale = float(i) / 64.0f;
          scale = 0.1f + 0.9f * scale * scale;
          sample *= scale;
          ssaoKernel.push_back(sample);
      }

      //GENERATE NOISE TEXTURE
      std::vector<glm::vec3> ssaoNoise;
      for(unsigned int i = 0; i < 16; i++) {
          glm::vec3 noise(randomFloats(generator) * 2.0f - 1.0f, randomFloats(generator) * 2.0f - 1.0f, 0.0f);
          ssaoNoise.push_back(noise);
      }
      GLuint noiseTexture;
      glCreateTextures(GL_TEXTURE_2D, 1, &noiseTexture);
      glTextureStorage2D(noiseTexture, 1, GL_RGBA32F, 4, 4);
      glTextureSubImage2D(noiseTexture, 0, 0, 0, 4, 4, GL_RGB, GL_FLOAT, &ssaoNoise[0]);
      glTextureParameteri(noiseTexture, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
      glTextureParameteri(noiseTexture, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      glTextureParameteri(noiseTexture, GL_TEXTURE_WRAP_S, GL_REPEAT);
      glTextureParameteri(noiseTexture, GL_TEXTURE_WRAP_T, GL_REPEAT);

      blur = RenderTexture(currentWidth, currentHeight, true);
      ssao = RenderTexture(currentWidth, currentHeight, true);
      gBuffer = GBuffer(currentWidth, currentHeight);
      computeOutput = EmptyTexture(currentWidth, currentHeight);

      Plane wallA(Vertex3DLit, 8, 8, 10.0, glm::angleAxis(glm::radians(-90.0f), glm::vec3(0.0, 0.0, 1.0)));
      Plane wallB(Vertex3DLit, 8, 8, 10.0, glm::angleAxis(glm::radians(90.0f), glm::vec3(1.0, 0.0, 0.0)));
      Plane floor(Vertex3DLit, 8, 8, 10.0);
      Quad quad(Vertex2D);

      const Mesh &wallAMesh = wallA.GetMesh();
      const Mesh &wallBMesh = wallB.GetMesh();
      const Mesh &floorMesh = floor.GetMesh();
      const Mesh &screen = quad.GetMesh();

      std::filesystem::path texturesPath = GetResourcesPath() / "textures";
      std::filesystem::path woodTexturePath = texturesPath / "wood.png";
      Texture woodTexture(woodTexturePath.string(), TextureType::DIFFUSE, 0); 

      std::filesystem::path modelsPath = GetResourcesPath() / "objects";
      std::filesystem::path backpackPath = modelsPath / "backpack" / "backpack.obj";
      Model backpack(Vertex3DLitFull, backpackPath);

      std::filesystem::path shadersPath = GetResourcesPath() / "shaders";
      std::filesystem::path vertexShaderPath = shadersPath / "objectGBuffer.vert";
      std::filesystem::path fragmentShaderPath = shadersPath / "objectGBuffer.frag";
      std::filesystem::path vertexShaderScreen = shadersPath / "lightVolume.vert";
      std::filesystem::path fragmentShaderDeferred = shadersPath / "deferredLightingSSAO.frag";
      std::filesystem::path vertexShaderLightPath = shadersPath / "objectFlatColor.vert";
      std::filesystem::path fragmentShaderLightPath = shadersPath / "objectFlatColor.frag";
      std::filesystem::path vertexShaderScreenQuad = shadersPath / "screenQuad.vert";
      std::filesystem::path fragmentShaderScreen = shadersPath / "tonemapping.frag";
      std::filesystem::path vertexShaderFlatGeometry = shadersPath / "flatGBuffer.vert";
      std::filesystem::path fragmentShaderFlatGeometry = shadersPath / "flatGBuffer.frag";
      std::filesystem::path fragmentShaderSSAO = shadersPath / "ssao.frag";
      std::filesystem::path fragmentShaderSSAOBlur = shadersPath / "ssaoBlur.frag";
      std::filesystem::path computeShaderBlackhole = shadersPath / "blackhole.glsl";

      ShaderProgram program;
      ShaderProgram deferredProgram;
      ShaderProgram lightProgram;
      ShaderProgram screenProgram;
      ShaderProgram flatGProgram;
      ShaderProgram ssaoProgram;
      ShaderProgram ssaoBlurProgram;
      ShaderProgram blackholeProgram;
      {
          ShaderVariants vertexGBuffer(vertexShaderPath.string(), ShaderType::VERTEX);
          ShaderVariants fragmentGBuffer(fragmentShaderPath.string(), ShaderType::FRAGMENT);
          ShaderVariants vertexScreen(vertexShaderScreen.string(), ShaderType::VERTEX);
          ShaderVariants fragmentDeferred(fragmentShaderDeferred.string(), ShaderType::FRAGMENT);
          ShaderVariants vertexLight(vertexShaderLightPath.string(), ShaderType::VERTEX);
          ShaderVariants fragmentLight(fragmentShaderLightPath.string(), ShaderType::FRAGMENT);
          ShaderVariants vertexScreenQuad(vertexShaderScreenQuad.string(), ShaderType::VERTEX);
          ShaderVariants fragmentScreen(fragmentShaderScreen.string(), ShaderType::FRAGMENT);
          ShaderVariants vertexFlatGeometry(vertexShaderFlatGeometry.string(), ShaderType::VERTEX);
          ShaderVariants fragmentFlatGeometry(fragmentShaderFlatGeometry.string(), ShaderType::FRAGMENT);
          ShaderVariants fragmentSSAO(fragmentShaderSSAO.string(), ShaderType::FRAGMENT);
          ShaderVariants fragmentSSAOBlur(fragmentShaderSSAOBlur.string(), ShaderType::FRAGMENT);
          ShaderVariants computeBlackhole(computeShaderBlackhole.string(), ShaderType::COMPUTE);

          program.AttachShader(vertexGBuffer.GetBaseShader());
          program.AttachShader(fragmentGBuffer.GetBaseShader());
          program.Compile();

          deferredProgram.AttachShader(vertexScreenQuad.GetBaseShader());
          deferredProgram.AttachShader(fragmentDeferred.GetBaseShader());
          deferredProgram.Compile();

          lightProgram.AttachShader(vertexLight.GetBaseShader());
          lightProgram.AttachShader(fragmentLight.GetBaseShader());
          lightProgram.Compile();

          screenProgram.AttachShader(vertexScreenQuad.GetBaseShader());
          screenProgram.AttachShader(fragmentScreen.GetBaseShader());
          screenProgram.Compile();

          flatGProgram.AttachShader(vertexFlatGeometry.GetBaseShader());
          flatGProgram.AttachShader(fragmentFlatGeometry.GetBaseShader());
          flatGProgram.Compile();

          ssaoProgram.AttachShader(vertexScreenQuad.GetBaseShader());
          ssaoProgram.AttachShader(fragmentSSAO.GetBaseShader());
          ssaoProgram.Compile();

          ssaoBlurProgram.AttachShader(vertexScreenQuad.GetBaseShader());
          ssaoBlurProgram.AttachShader(fragmentSSAOBlur.GetBaseShader());
          ssaoBlurProgram.Compile();

          blackholeProgram.AttachShader(computeBlackhole.GetBaseShader());
          blackholeProgram.Compile();
      }

      CameraData cameraData;
      UniformBlock cameraMatrices("CameraData", 2, sizeof(CameraData), &cameraData);
      program.BindUniformBlock(cameraMatrices.GetBindingPoint(), cameraMatrices.GetName());
      lightProgram.BindUniformBlock(cameraMatrices.GetBindingPoint(), cameraMatrices.GetName());
      flatGProgram.BindUniformBlock(cameraMatrices.GetBindingPoint(), cameraMatrices.GetName());
      blackholeProgram.BindUniformBlock(cameraMatrices.GetBindingPoint(), cameraMatrices.GetName());

      Sampler globalSampler;
      globalSampler.SetMinFilter(GL_LINEAR_MIPMAP_LINEAR);
      globalSampler.SetMagFilter(GL_LINEAR);
      globalSampler.SetWrapS(GL_CLAMP_TO_EDGE);
      globalSampler.SetWrapT(GL_CLAMP_TO_EDGE);

      glEnable(GL_CULL_FACE);
      glCullFace(GL_BACK);
      glFrontFace(GL_CCW);

      glEnable(GL_DEPTH_TEST);

      glEnable(GL_MULTISAMPLE);

      glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);

      glClearColor(0.1f, 0.1f, 0.1f, 1.0f);

      //Uncomment for drawing as wireframe
      //glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);

      while (!glfwWindowShouldClose(window)) {
          float currentTime = static_cast<float>(glfwGetTime());
          deltaTime = currentTime - lastTime;
          float fps = 1.0f / deltaTime;
          lastTime = currentTime;

          glfwSetWindowTitle(window, ("Basic OpenGL Engine - FPS: " + std::to_string(fps)).c_str());
          ProcessInput(window);

          cameraData.view = camera.GetViewMatrix();
          cameraData.projection = glm::perspective(glm::radians(camera.GetZoom()), static_cast<float>(currentWidth) / currentHeight, 0.1f, 100.0f);
          cameraData.viewPosition = camera.GetPosition();
          cameraMatrices.UpdateData(&cameraData, sizeof(CameraData));
          cameraMatrices.Bind();

          // GEOMETRY PASS
          gBuffer.BindFBO();
          glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
          glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
          glEnable(GL_DEPTH_TEST);
          glDisable(GL_FRAMEBUFFER_SRGB);
          program.Bind();
          glm::mat4 model(1.0f);
          model = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.5f, -5.0f));
          program.SetMat4("model", model);
          backpack.Draw(program, globalSampler);

          flatGProgram.Bind();
          woodTexture.Bind();
          flatGProgram.SetInt("uDiffuse", 0);
          flatGProgram.SetFloat("uSpecular", 0.85f);
          model = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -0.5f, -5.0f));
          flatGProgram.SetMat4("model", model);
          floorMesh.Draw(flatGProgram);
          model = glm::translate(glm::mat4(1.0f), glm::vec3(-5.0f, 4.5f, -5.0f));
          flatGProgram.SetMat4("model", model);
          wallAMesh.Draw(flatGProgram);
          model = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 4.5f, -10.0f));
          flatGProgram.SetMat4("model", model);
          wallBMesh.Draw(flatGProgram);
          woodTexture.Unbind();

          // SSAO PASS
          ssao.BindFBO();
          glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
          glClear(GL_COLOR_BUFFER_BIT);
          glDisable(GL_DEPTH_TEST);
          ssaoProgram.Bind();
          ssaoProgram.SetInt("gPosition", 0);
          glBindSampler(0, 0);
          gBuffer.BindTexture(0, 0);
          ssaoProgram.SetInt("gNormal", 1);
          glBindSampler(1, 0);
          gBuffer.BindTexture(1, 1);
          ssaoProgram.SetInt("texNoise", 2);
          glBindSampler(2, 0);
          glBindTextureUnit(2, noiseTexture);
          ssaoProgram.SetVec2("screenSize", currentWidth, currentHeight);
          for(unsigned int i = 0; i < 64; i++) {
              ssaoProgram.SetVec3("samples[" + std::to_string(i) + "]", ssaoKernel[i]);
          }
          ssaoProgram.SetMat4("projection", cameraData.projection);
          screen.Draw(ssaoProgram);

          //BLACKHOLE PASS
          blackholeProgram.Bind();
          blackholeProgram.SetInt("gPosition", 0);
          gBuffer.BindTexture(0, 0);
          blackholeProgram.SetInt("gAlbedo", 1);
          gBuffer.BindTexture(1, 2);
          glBindImageTexture(0, computeOutput.GetID(), 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F);
          glDispatchCompute(std::ceil(currentWidth/8), std::ceil(currentHeight/8), 1);
          glMemoryBarrier(GL_ALL_BARRIER_BITS);

          //SSAO BLUR PASS
          blur.BindFBO();
          glClear(GL_COLOR_BUFFER_BIT);
          glDisable(GL_DEPTH_TEST);
          ssaoBlurProgram.Bind();
          ssaoBlurProgram.SetInt("ssaoInput", 0);
          ssao.BindTexture(0);
          screen.Draw(ssaoBlurProgram);

          // LIGHTING PASS
          glBindFramebuffer(GL_FRAMEBUFFER, 0);
          glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
          glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
          glDisable(GL_DEPTH_TEST);
          glEnable(GL_FRAMEBUFFER_SRGB);
          deferredProgram.Bind();
          deferredProgram.SetInt("gPosition", 0);
          gBuffer.BindTexture(0, 0);
          deferredProgram.SetInt("gNormal", 1);
          gBuffer.BindTexture(1, 1);
          deferredProgram.SetInt("gAlbedo", 2);
          computeOutput.Bind(2);
          deferredProgram.SetInt("ssao", 3);
          glBindSampler(3, 0);
          blur.BindTexture(3);
          const float linear = 0.09;
          const float quadratic = 0.032f;
          deferredProgram.SetFloat("light.Linear", linear);
          deferredProgram.SetFloat("light.Quadratic", quadratic);
          deferredProgram.SetVec3("light.Position", glm::vec3(0.0f, 4.0f, 2.0f));
          deferredProgram.SetVec3("light.Color", glm::vec3(0.2f, 0.2f, 0.7f));
          screen.Draw(deferredProgram);

          glfwSwapBuffers(window);
          glfwPollEvents();
      }
      GetError();
  }

  glfwTerminate();
  return 0;
}

void ProcessInput(GLFWwindow* window) {
    if(glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS && cursorInGame) {
        cursorInGame = false;
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }

    if(glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS && !cursorInGame) {
        cursorInGame = true;
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    }

    if(glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS)
        camera.ProcessKeyboardSpeed(true);
    else
        camera.ProcessKeyboardSpeed(false);

    if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS)
        camera.ProcessKeyboardMovement(CameraMovement::FORWARD, deltaTime);
    if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS)
        camera.ProcessKeyboardMovement(CameraMovement::BACKWARD, deltaTime);
    if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS)
        camera.ProcessKeyboardMovement(CameraMovement::LEFT, deltaTime);
    if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS)
        camera.ProcessKeyboardMovement(CameraMovement::RIGHT, deltaTime);
    if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS)
        camera.ProcessKeyboardMovement(CameraMovement::DOWN, deltaTime);
    if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS)
        camera.ProcessKeyboardMovement(CameraMovement::UP, deltaTime);
}

void FramebufferSizeCallback(GLFWwindow *window, int width, int height) {
    currentWidth = width;
    currentHeight = height;
    ssao = RenderTexture(currentWidth, currentHeight, true);
    blur = RenderTexture(currentWidth, currentHeight, true);
    gBuffer = GBuffer(currentWidth, currentHeight);
    computeOutput = EmptyTexture(currentWidth, currentHeight);
    glViewport(0, 0, width, height);
}

void CursorCallback(GLFWwindow* window, double xposIn, double yposIn) {
    if(!cursorInGame) {
        firstCursorClick = true;
        return;
    }

    float xpos = static_cast<float>(xposIn);
    float ypos = static_cast<float>(yposIn);

    if (firstCursorClick)
    {
        lastCursorX = xpos;
        lastCursorY = ypos;
        firstCursorClick = false;
    }

    float xoffset = xpos - lastCursorX;
    float yoffset = lastCursorY - ypos;

    lastCursorX = xpos;
    lastCursorY = ypos;

    camera.ProcessMouseMovement(xoffset, yoffset);
}

void ScrollCallback(GLFWwindow* window, double xoffset, double yoffset) {
    camera.ProcessMouseScroll(static_cast<float>(yoffset));
}
