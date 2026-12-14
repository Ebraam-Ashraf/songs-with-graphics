#include "core/GL.hpp"

#include <SDL.h>
#include <SDL_image.h>
#include <fstream>
#include <sstream>
#include <vector>

namespace lc::gl {

PFNGLCREATESHADERPROC CreateShader = nullptr;
PFNGLSHADERSOURCEPROC ShaderSource = nullptr;
PFNGLCOMPILESHADERPROC CompileShader = nullptr;
PFNGLGETSHADERIVPROC GetShaderiv = nullptr;
PFNGLGETSHADERINFOLOGPROC GetShaderInfoLog = nullptr;
PFNGLDELETESHADERPROC DeleteShader = nullptr;

PFNGLCREATEPROGRAMPROC CreateProgram = nullptr;
PFNGLATTACHSHADERPROC AttachShader = nullptr;
PFNGLLINKPROGRAMPROC LinkProgram = nullptr;
PFNGLGETPROGRAMIVPROC GetProgramiv = nullptr;
PFNGLGETPROGRAMINFOLOGPROC GetProgramInfoLog = nullptr;
PFNGLDELETEPROGRAMPROC DeleteProgram = nullptr;
PFNGLUSEPROGRAMPROC UseProgram = nullptr;

PFNGLGETUNIFORMLOCATIONPROC GetUniformLocation = nullptr;
PFNGLUNIFORM1IPROC Uniform1i = nullptr;
PFNGLUNIFORM1FPROC Uniform1f = nullptr;
PFNGLUNIFORM2FPROC Uniform2f = nullptr;
PFNGLUNIFORM3FPROC Uniform3f = nullptr;
PFNGLUNIFORM4FPROC Uniform4f = nullptr;
PFNGLUNIFORM1FVPROC Uniform1fv = nullptr;
PFNGLUNIFORM2FVPROC Uniform2fv = nullptr;
PFNGLUNIFORM3FVPROC Uniform3fv = nullptr;
PFNGLUNIFORM4FVPROC Uniform4fv = nullptr;

PFNGLGENVERTEXARRAYSPROC GenVertexArrays = nullptr;
PFNGLDELETEVERTEXARRAYSPROC DeleteVertexArrays = nullptr;
PFNGLBINDVERTEXARRAYPROC BindVertexArray = nullptr;
PFNGLGENBUFFERSPROC GenBuffers = nullptr;
PFNGLDELETEBUFFERSPROC DeleteBuffers = nullptr;
PFNGLBINDBUFFERPROC BindBuffer = nullptr;
PFNGLBUFFERDATAPROC BufferData = nullptr;
PFNGLENABLEVERTEXATTRIBARRAYPROC EnableVertexAttribArray = nullptr;
PFNGLVERTEXATTRIBPOINTERPROC VertexAttribPointer = nullptr;
PFNGLACTIVETEXTUREPROC ActiveTexture = nullptr;
PFNGLGENERATEMIPMAPPROC GenerateMipmap = nullptr;

PFNGLGENFRAMEBUFFERSPROC GenFramebuffers = nullptr;
PFNGLDELETEFRAMEBUFFERSPROC DeleteFramebuffers = nullptr;
PFNGLBINDFRAMEBUFFERPROC BindFramebuffer = nullptr;
PFNGLFRAMEBUFFERTEXTURE2DPROC FramebufferTexture2D = nullptr;
PFNGLCHECKFRAMEBUFFERSTATUSPROC CheckFramebufferStatus = nullptr;

namespace {

GLuint gFullscreenVao = 0;

constexpr const char* kFullscreenVert = R"GLSL(
#version 330 core
out vec2 vUv;
void main() {
    vec2 pos = vec2((gl_VertexID == 1) ? 3.0 : -1.0,
                    (gl_VertexID == 2) ? 3.0 : -1.0);
    gl_Position = vec4(pos, 0.0, 1.0);
    // (0,0) top-left, (1,1) bottom-right
    vUv = vec2(pos.x * 0.5 + 0.5, 0.5 - pos.y * 0.5);
}
)GLSL";

template <typename T>
bool loadFn(void* (*getProc)(const char*), T& fn, const char* name) {
    fn = reinterpret_cast<T>(getProc(name));
    if (!fn) {
        SDL_Log("OpenGL: missing function %s", name);
        return false;
    }
    return true;
}

GLuint compileStage(GLenum type, const char* src, std::string* errOut) {
    GLuint s = CreateShader(type);
    ShaderSource(s, 1, &src, nullptr);
    CompileShader(s);
    GLint ok = 0;
    GetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        GetShaderiv(s, GL_INFO_LOG_LENGTH, &len);
        std::string msg(len > 0 ? len : 1, '\0');
        if (len > 0) GetShaderInfoLog(s, len, nullptr, msg.data());
        if (errOut) *errOut = msg;
        SDL_Log("GL shader compile error: %s", msg.c_str());
        DeleteShader(s);
        return 0;
    }
    return s;
}

bool readFileText(const std::string& path, std::string& out) {
    std::ifstream f(path);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

} // namespace

bool init(void* (*getProc)(const char*)) {
    auto resolver = getProc ? getProc : +[](const char* name) -> void* {
        return SDL_GL_GetProcAddress(name);
    };

    bool ok = true;
    ok &= loadFn(resolver, CreateShader, "glCreateShader");
    ok &= loadFn(resolver, ShaderSource, "glShaderSource");
    ok &= loadFn(resolver, CompileShader, "glCompileShader");
    ok &= loadFn(resolver, GetShaderiv, "glGetShaderiv");
    ok &= loadFn(resolver, GetShaderInfoLog, "glGetShaderInfoLog");
    ok &= loadFn(resolver, DeleteShader, "glDeleteShader");

    ok &= loadFn(resolver, CreateProgram, "glCreateProgram");
    ok &= loadFn(resolver, AttachShader, "glAttachShader");
    ok &= loadFn(resolver, LinkProgram, "glLinkProgram");
    ok &= loadFn(resolver, GetProgramiv, "glGetProgramiv");
    ok &= loadFn(resolver, GetProgramInfoLog, "glGetProgramInfoLog");
    ok &= loadFn(resolver, DeleteProgram, "glDeleteProgram");
    ok &= loadFn(resolver, UseProgram, "glUseProgram");

    ok &= loadFn(resolver, GetUniformLocation, "glGetUniformLocation");
    ok &= loadFn(resolver, Uniform1i, "glUniform1i");
    ok &= loadFn(resolver, Uniform1f, "glUniform1f");
    ok &= loadFn(resolver, Uniform2f, "glUniform2f");
    ok &= loadFn(resolver, Uniform3f, "glUniform3f");
    ok &= loadFn(resolver, Uniform4f, "glUniform4f");
    ok &= loadFn(resolver, Uniform1fv, "glUniform1fv");
    ok &= loadFn(resolver, Uniform2fv, "glUniform2fv");
    ok &= loadFn(resolver, Uniform3fv, "glUniform3fv");
    ok &= loadFn(resolver, Uniform4fv, "glUniform4fv");

    ok &= loadFn(resolver, GenVertexArrays, "glGenVertexArrays");
    ok &= loadFn(resolver, DeleteVertexArrays, "glDeleteVertexArrays");
    ok &= loadFn(resolver, BindVertexArray, "glBindVertexArray");
    ok &= loadFn(resolver, GenBuffers, "glGenBuffers");
    ok &= loadFn(resolver, DeleteBuffers, "glDeleteBuffers");
    ok &= loadFn(resolver, BindBuffer, "glBindBuffer");
    ok &= loadFn(resolver, BufferData, "glBufferData");
    ok &= loadFn(resolver, EnableVertexAttribArray, "glEnableVertexAttribArray");
    ok &= loadFn(resolver, VertexAttribPointer, "glVertexAttribPointer");
    ok &= loadFn(resolver, ActiveTexture, "glActiveTexture");
    ok &= loadFn(resolver, GenerateMipmap, "glGenerateMipmap");

    ok &= loadFn(resolver, GenFramebuffers, "glGenFramebuffers");
    ok &= loadFn(resolver, DeleteFramebuffers, "glDeleteFramebuffers");
    ok &= loadFn(resolver, BindFramebuffer, "glBindFramebuffer");
    ok &= loadFn(resolver, FramebufferTexture2D, "glFramebufferTexture2D");
    ok &= loadFn(resolver, CheckFramebufferStatus, "glCheckFramebufferStatus");

    if (!ok) return false;

    if (!gFullscreenVao) {
        GenVertexArrays(1, &gFullscreenVao);
    }
    return gFullscreenVao != 0;
}

void shutdown() {
    if (gFullscreenVao && DeleteVertexArrays) {
        DeleteVertexArrays(1, &gFullscreenVao);
        gFullscreenVao = 0;
    }
}

GLuint compileProgram(const char* vertSrc, const char* fragSrc, std::string* errOut) {
    GLuint vs = compileStage(GL_VERTEX_SHADER, vertSrc, errOut);
    if (!vs) return 0;
    GLuint fs = compileStage(GL_FRAGMENT_SHADER, fragSrc, errOut);
    if (!fs) {
        DeleteShader(vs);
        return 0;
    }

    GLuint prog = CreateProgram();
    AttachShader(prog, vs);
    AttachShader(prog, fs);
    LinkProgram(prog);
    DeleteShader(vs);
    DeleteShader(fs);

    GLint ok = 0;
    GetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        GetProgramiv(prog, GL_INFO_LOG_LENGTH, &len);
        std::string msg(len > 0 ? len : 1, '\0');
        if (len > 0) GetProgramInfoLog(prog, len, nullptr, msg.data());
        if (errOut) *errOut = msg;
        SDL_Log("GL program link error: %s", msg.c_str());
        DeleteProgram(prog);
        return 0;
    }
    return prog;
}

GLuint loadFragmentShader(const std::string& path, std::string* errOut) {
    std::string src;
    if (!readFileText(path, src)) {
        if (char* base = SDL_GetBasePath()) {
            const std::string alt = std::string(base) + path;
            SDL_free(base);
            readFileText(alt, src);
        }
    }
    if (src.empty()) {
        if (errOut) *errOut = "Cannot read shader file: " + path;
        SDL_Log("GL shader read failed: %s", path.c_str());
        return 0;
    }
    return compileProgram(kFullscreenVert, src.c_str(), errOut);
}

GLuint loadTexture(const std::string& path, int* outW, int* outH) {
    SDL_Surface* raw = IMG_Load(path.c_str());
    if (!raw) {
        if (char* base = SDL_GetBasePath()) {
            const std::string alt = std::string(base) + path;
            SDL_free(base);
            raw = IMG_Load(alt.c_str());
        }
    }
    if (!raw) {
        SDL_Log("GL texture load failed '%s': %s", path.c_str(), IMG_GetError());
        return 0;
    }

    SDL_Surface* rgba = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_RGBA32, 0);
    SDL_FreeSurface(raw);
    if (!rgba) return 0;

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, rgba->pitch / 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, rgba->w, rgba->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba->pixels);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);

    GenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    if (outW) *outW = rgba->w;
    if (outH) *outH = rgba->h;
    SDL_FreeSurface(rgba);
    return tex;
}

void drawFullscreen() {
    BindVertexArray(gFullscreenVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

} // namespace lc::gl
