#include <stddef.h>
#include <stdio.h>
#include <stdint.h>
#include "world/impostor.h"
#include "world/objects.h"
#include "maths/mat4.h"
#include "render/gl_loader.h"

#define SIZE 128                      /* pixels per view */

#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER          0x8D40
#define GL_RENDERBUFFER         0x8D41
#define GL_COLOR_ATTACHMENT0    0x8CE0
#define GL_DEPTH_ATTACHMENT     0x8D00
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif
#ifndef GL_FRAMEBUFFER_BINDING
#define GL_FRAMEBUFFER_BINDING  0x8CA6
#endif
#ifndef GL_DEPTH_COMPONENT24
#define GL_DEPTH_COMPONENT24    0x81A6
#endif

/* gl_loader has no framebuffers, so fetch them here */
#ifndef __YGGDRASIL__
#ifdef _WIN32
#include <windows.h>
#define get_proc(n) ((void*)wglGetProcAddress(n))
#define CALLING WINAPI
#else
extern void (*glXGetProcAddressARB(const unsigned char*))(void);
#define get_proc(n) ((void*)glXGetProcAddressARB((const unsigned char*)(n)))
#define CALLING
#endif
#define FUNCTIONS(X) \
    X(void,   GenFramebuffers,         (GLsizei, GLuint*)) \
    X(void,   BindFramebuffer,         (GLenum, GLuint)) \
    X(void,   FramebufferTexture2D,    (GLenum, GLenum, GLenum, GLuint, GLint)) \
    X(void,   GenRenderbuffers,        (GLsizei, GLuint*)) \
    X(void,   BindRenderbuffer,        (GLenum, GLuint)) \
    X(void,   RenderbufferStorage,     (GLenum, GLenum, GLsizei, GLsizei)) \
    X(void,   FramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint)) \
    X(GLenum, CheckFramebufferStatus,  (GLenum)) \
    X(void,   DeleteFramebuffers,      (GLsizei, const GLuint*)) \
    X(void,   DeleteRenderbuffers,     (GLsizei, const GLuint*)) \
    X(void,   GenerateMipmap,          (GLenum))
#define DECLARE(r, name, args) typedef r (CALLING* Fn##name) args; static Fn##name im##name;
FUNCTIONS(DECLARE)
#define LOAD(r, name, args) im##name = (Fn##name)get_proc("gl" #name); ok = ok && im##name;
#define GLSL_HEADER "#version 330 core\n"
#else
#define imGenFramebuffers         glGenFramebuffers
#define imBindFramebuffer         glBindFramebuffer
#define imFramebufferTexture2D    glFramebufferTexture2D
#define imGenRenderbuffers        glGenRenderbuffers
#define imBindRenderbuffer        glBindRenderbuffer
#define imRenderbufferStorage     glRenderbufferStorage
#define imFramebufferRenderbuffer glFramebufferRenderbuffer
#define imCheckFramebufferStatus  glCheckFramebufferStatus
#define imDeleteFramebuffers      glDeleteFramebuffers
#define imDeleteRenderbuffers     glDeleteRenderbuffers
#define imGenerateMipmap          glGenerateMipmap
#define GLSL_HEADER "#version 300 es\nprecision highp float;\n"
#endif

static GLuint s_program;
static GLint  s_loc_view, s_loc_mode;
static bool   s_ready;

static const char* s_vert = GLSL_HEADER
    "layout(location = 0) in vec3 a_pos;\n"
    "layout(location = 1) in vec3 a_normal;\n"
    "layout(location = 2) in vec2 a_uv;\n"
    "uniform mat4 u_view;\n"
    "out vec3 v_normal;\n"
    "out vec2 v_uv;\n"
    "void main() {\n"
    "    v_normal = a_normal;\n"
    "    v_uv = a_uv;\n"
    "    gl_Position = u_view * vec4(a_pos, 1.0);\n"
    "}\n";

static const char* s_frag = GLSL_HEADER
    "in vec3 v_normal;\n"
    "in vec2 v_uv;\n"
    "uniform sampler2D u_albedo;\n"
    "uniform int u_mode;\n"
    "out vec4 frag_color;\n"
    "void main() {\n"
    "    vec4 texel = texture(u_albedo, v_uv);\n"
    "    if (texel.a < 0.5) discard;\n"
    "    vec3 n = normalize(v_normal) * (gl_FrontFacing ? 1.0 : -1.0);\n"
    "    frag_color = u_mode == 0 ? vec4(texel.rgb, 1.0) : vec4(n * 0.5 + 0.5, 1.0);\n"
    "}\n";

static GLuint compile(GLenum type, const char* src)
{
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &src, NULL);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(shader, sizeof(log), NULL, log);
        fprintf(stderr, "impostor: shader error:\n%s\n", log);
    }
    return shader;
}

void impostor_init(void)
{
    bool ok = true;
#ifndef __YGGDRASIL__
    FUNCTIONS(LOAD)
#endif
    if (!ok) { fprintf(stderr, "impostor: framebuffers not available\n"); return; }

    GLuint vert = compile(GL_VERTEX_SHADER, s_vert);
    GLuint frag = compile(GL_FRAGMENT_SHADER, s_frag);
    s_program = glCreateProgram();
    glAttachShader(s_program, vert);
    glAttachShader(s_program, frag);
    glLinkProgram(s_program);
    glDeleteShader(vert);
    glDeleteShader(frag);
    s_loc_view = glGetUniformLocation(s_program, "u_view");
    s_loc_mode = glGetUniformLocation(s_program, "u_mode");
    s_ready = true;
}

void impostor_free(void)
{
    if (s_program) glDeleteProgram(s_program);
    s_program = 0;
    s_ready = false;
}

bool impostor_capture(unsigned vao, int indices, const unsigned maps[4],
                      float height, float radius, unsigned background,
                      unsigned* albedo, unsigned* normal)
{
    if (!s_ready || height <= 0.0f || radius <= 0.0f) return false;

    GLint before = 0, viewport[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &before);
    glGetIntegerv(GL_VIEWPORT, viewport);

    GLuint framebuffer, depth, textures[2];
    imGenFramebuffers(1, &framebuffer);
    imBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    imGenRenderbuffers(1, &depth);
    imBindRenderbuffer(GL_RENDERBUFFER, depth);
    imRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, SIZE * 2, SIZE);
    imFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);

    glGenTextures(2, textures);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glUseProgram(s_program);             /* u_albedo stays on unit 0 */
    objects_bind_maps(maps);
    glBindVertexArray(vao);

    bool ok = true;
    for (int mode = 0; mode < 2 && ok; mode++) {
        glBindTexture(GL_TEXTURE_2D, textures[mode]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, SIZE * 2, SIZE, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        imFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[mode], 0);
        ok = imCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glBindTexture(GL_TEXTURE_2D, maps[0]);

        glViewport(0, 0, SIZE * 2, SIZE);
        if (mode == 0)
            glClearColor((background & 255) / 255.0f, ((background >> 8) & 255) / 255.0f,
                         ((background >> 16) & 255) / 255.0f, 0.0f);
        else
            glClearColor(0.5f, 1.0f, 0.5f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glUniform1i(s_loc_mode, mode);

        /* Orthographic: looking down -Z, then down -X */
        for (int side = 0; side < 2; side++) {
            Mat4 m = {0};
            m.m[side ? 2 : 0][0] = (side ? -1.0f : 1.0f) / radius;
            m.m[1][1] = 2.0f / height;
            m.m[side ? 0 : 2][2] = -1.0f / (radius * 1.5f);
            m.m[3][1] = -1.0f;
            m.m[3][3] = 1.0f;
            glViewport(side * SIZE, 0, SIZE, SIZE);
            glUniformMatrix4fv(s_loc_view, 1, GL_FALSE, &m.m[0][0]);
            glDrawElements(GL_TRIANGLES, indices, GL_UNSIGNED_INT, NULL);
        }
    }

    glBindVertexArray(0);
    imBindFramebuffer(GL_FRAMEBUFFER, (GLuint)before);
    imDeleteFramebuffers(1, &framebuffer);
    imDeleteRenderbuffers(1, &depth);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    for (int i = 0; i < 2 && ok; i++) {
        glBindTexture(GL_TEXTURE_2D, textures[i]);
        imGenerateMipmap(GL_TEXTURE_2D);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    if (!ok) { glDeleteTextures(2, textures); return false; }
    *albedo = textures[0];
    *normal = textures[1];
    return true;
}