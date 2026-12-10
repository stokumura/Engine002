#include "EmptyTexture.h"

EmptyTexture::EmptyTexture() {}

EmptyTexture::EmptyTexture(unsigned int width, unsigned int height) : width(width), height(height) {
    glCreateTextures(GL_TEXTURE_2D, 1, &ID);
    glTextureParameteri(ID, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(ID, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTextureParameteri(ID, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(ID, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureStorage2D(ID, 1, GL_RGBA32F, width, height);
}

EmptyTexture::~EmptyTexture() {
    glDeleteTextures(1, &ID);
}

EmptyTexture::EmptyTexture(EmptyTexture &&other) noexcept : ID(other.ID), width(other.width), height(other.height){
    other.ID = 0;
    other.width = 0;
    other.height = 0;
}

EmptyTexture &EmptyTexture::operator=(EmptyTexture &&other) noexcept {
    if(this == &other) return *this;

    if(ID != 0) glDeleteTextures(1, &ID);
    ID = other.ID;
    width = other.width;
    height = other.height;

    other.ID = 0;
    other.width = 0;
    other.height = 0;

    return *this;
}

void EmptyTexture::Bind(GLuint unit) const {
    glBindTextureUnit(unit, ID);
}
