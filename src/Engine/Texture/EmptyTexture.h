#pragma once

#include <glad/gl.h>

class EmptyTexture {
    public:
        EmptyTexture();
        EmptyTexture(unsigned int width, unsigned int height);
        ~EmptyTexture();

        EmptyTexture(const EmptyTexture &other) = delete;
        EmptyTexture &operator=(const EmptyTexture &other) = delete;

        EmptyTexture(EmptyTexture &&other) noexcept;
        EmptyTexture &operator=(EmptyTexture &&other) noexcept;

        void Bind(GLuint unit) const;

        GLuint GetID() const { return ID; }
    private:
        unsigned int ID;
        unsigned int width;
        unsigned int height;
};
