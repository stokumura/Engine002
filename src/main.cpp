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
#include "Engine/Mesh/VertexAttribute.h"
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

RenderTexture render;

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
      render = RenderTexture(currentWidth, currentHeight, true);

      Quad quad(Vertex2D);
      Sphere sphereModel(Vertex3DLit, 2.0f, 32, 32);
      Sphere lightModel(Vertex3DLit, 0.125f, 16, 16);

      const Mesh &screen = quad.GetMesh();
      const Mesh &mesh = sphereModel.GetMesh();
      const Mesh &lightMesh = lightModel.GetMesh();

      std::filesystem::path texturesPath = GetResourcesPath() / "textures";

      std::filesystem::path modelsPath = GetResourcesPath() / "objects";

      std::filesystem::path shadersPath = GetResourcesPath() / "shaders";
      std::filesystem::path vertexShaderPath = shadersPath / "pbrFlat.vert";
      std::filesystem::path fragmentShaderPath = shadersPath / "pbrFlat.frag";
      std::filesystem::path vertexShaderLight = shadersPath / "objectFlatColor.vert";
      std::filesystem::path fragmentShaderLight = shadersPath / "objectFlatColor.frag";
      std::filesystem::path vertexShaderScreenQuad = shadersPath / "screenQuad.vert";

      ShaderProgram program;
      ShaderProgram lightProgram;
      {
          ShaderVariants vertex(vertexShaderPath.string(), ShaderType::VERTEX);
          ShaderVariants fragment(fragmentShaderPath.string(), ShaderType::FRAGMENT);
          ShaderVariants vertexLight(vertexShaderLight.string(), ShaderType::VERTEX);
          ShaderVariants fragmentLight(fragmentShaderLight.string(), ShaderType::FRAGMENT);

          program.AttachShader(vertex.GetBaseShader());
          program.AttachShader(fragment.GetBaseShader());
          program.Compile();

          lightProgram.AttachShader(vertexLight.GetBaseShader());
          lightProgram.AttachShader(fragmentLight.GetBaseShader());
          lightProgram.Compile();
      }

      CameraData cameraData;
      UniformBlock cameraMatrices("CameraData", 2, sizeof(CameraData), &cameraData);
      program.BindUniformBlock(cameraMatrices.GetBindingPoint(), cameraMatrices.GetName());
      lightProgram.BindUniformBlock(cameraMatrices.GetBindingPoint(), cameraMatrices.GetName());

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

      //Uncomment for drawing as wireframe
      //glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);

      glm::vec3 lightColors[4] {
        glm::vec3(1.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(0.0f, 0.0f, 1.0f),
        glm::vec3(1.0f, 1.0f, 1.0f),
      };

      program.Bind();
      program.SetInt("numLights", 4);
      program.SetVec3("lightColors[0]", lightColors[0]);
      program.SetVec3("lightColors[1]", lightColors[1]);
      program.SetVec3("lightColors[2]", lightColors[2]);
      program.SetVec3("lightColors[3]", lightColors[3]);

      glm::vec3 lightPositions[4];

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

          //PBR
          glBindFramebuffer(GL_FRAMEBUFFER, 0);
          glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
          glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
          glEnable(GL_DEPTH_TEST);
          glEnable(GL_FRAMEBUFFER_SRGB);
          glm::mat4 model(1.0f);
          float height = 3.0f;
          float radius = 2.0f;
          float angularSpeed = 15.0f;
          lightProgram.Bind();
          for(unsigned int i = 0; i < 4; i++) {
            float offset = 90.0f * i;
            float angle = glm::radians(currentTime * angularSpeed + offset);
            float x = std::cos(angle) * radius;
            float y = height;
            float z = std::sin(angle) * radius;
            lightPositions[i] = glm::vec3(x, y, z);
            model = glm::translate(glm::mat4(1.0f), lightPositions[i]);
            lightProgram.SetMat4("model", model);
            lightProgram.SetVec3("uAlbedoFlatColor", glm::vec3(1.0f, 1.0f, 1.0f));
            lightProgram.SetVec3("uLightColor", lightColors[i]);
            lightMesh.Draw(lightProgram);
          }

          program.Bind();
          model = glm::mat4(1.0f);
          program.SetMat4("model", model);
          program.SetMat3("normal", glm::inverse(glm::transpose(glm::mat3(model))));
          program.SetVec3("lightPositions[0]", lightPositions[0]);
          program.SetVec3("lightPositions[1]", lightPositions[1]);
          program.SetVec3("lightPositions[2]", lightPositions[2]);
          program.SetVec3("lightPositions[3]", lightPositions[3]);
          program.SetVec3("mat.albedo", glm::vec3(1.0f, 0.0f, 0.0f));
          program.SetFloat("mat.metallic", 0.75f);
          program.SetFloat("mat.roughness", 0.25f);
          program.SetFloat("mat.ao", 0.75f);
          mesh.Draw(program);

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
    render = RenderTexture(currentWidth, currentHeight, true);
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
