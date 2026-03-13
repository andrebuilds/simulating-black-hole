#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <vector>
#include <iostream>
#define _USE_MATH_DEFINES
#include <cmath>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static const double PHYS_C = 299792458.0;
static const double PHYS_G = 6.67430e-11;

struct Ray;
void rk4Step(Ray& ray, double dl, double rs);

// Shader sources for modern 2D rendering
static const char* vertexSrc = R"(
#version 330 core
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aColor;
uniform mat4 projection;
out vec4 vColor;
void main() {
    gl_Position = projection * vec4(aPos, 0.0, 1.0);
    vColor = aColor;
})";

static const char* fragmentSrc = R"(
#version 330 core
in vec4 vColor;
out vec4 FragColor;
void main() {
    FragColor = vColor;
})";

struct Engine {
    GLFWwindow* window;
    GLuint shaderProgram;
    GLuint VAO, VBO;
    GLint projLoc;
    int WIDTH = 800;
    int HEIGHT = 600;
    float width = 100000000000.0f;
    float height = 75000000000.0f;
    float offsetX = 0.0f, offsetY = 0.0f;
    bool middleMousePressed = false;
    double lastMouseX = 0.0, lastMouseY = 0.0;

    Engine() {
        if (!glfwInit()) {
            std::cerr << "Failed to initialize GLFW" << std::endl;
            exit(EXIT_FAILURE);
        }
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        window = glfwCreateWindow(WIDTH, HEIGHT, "Black Hole 2D Lensing", nullptr, nullptr);
        if (!window) {
            std::cerr << "Failed to create GLFW window" << std::endl;
            glfwTerminate();
            exit(EXIT_FAILURE);
        }
        glfwMakeContextCurrent(window);
        glewExperimental = GL_TRUE;
        if (glewInit() != GLEW_OK) {
            std::cerr << "Failed to initialize GLEW" << std::endl;
            glfwDestroyWindow(window);
            glfwTerminate();
            exit(EXIT_FAILURE);
        }
        glViewport(0, 0, WIDTH, HEIGHT);

        // Compile shaders
        GLuint vs = glCreateShader(GL_VERTEX_SHADER);
        glShaderSource(vs, 1, &vertexSrc, nullptr);
        glCompileShader(vs);
        {
            GLint ok; glGetShaderiv(vs, GL_COMPILE_STATUS, &ok);
            if (!ok) {
                GLint len; glGetShaderiv(vs, GL_INFO_LOG_LENGTH, &len);
                std::vector<char> log(len);
                glGetShaderInfoLog(vs, len, nullptr, log.data());
                std::cerr << "2D vertex shader error:\n" << log.data() << "\n";
                exit(EXIT_FAILURE);
            }
        }
        GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
        glShaderSource(fs, 1, &fragmentSrc, nullptr);
        glCompileShader(fs);
        {
            GLint ok; glGetShaderiv(fs, GL_COMPILE_STATUS, &ok);
            if (!ok) {
                GLint len; glGetShaderiv(fs, GL_INFO_LOG_LENGTH, &len);
                std::vector<char> log(len);
                glGetShaderInfoLog(fs, len, nullptr, log.data());
                std::cerr << "2D fragment shader error:\n" << log.data() << "\n";
                exit(EXIT_FAILURE);
            }
        }
        shaderProgram = glCreateProgram();
        glAttachShader(shaderProgram, vs);
        glAttachShader(shaderProgram, fs);
        glLinkProgram(shaderProgram);
        glDeleteShader(vs);
        glDeleteShader(fs);
        projLoc = glGetUniformLocation(shaderProgram, "projection");

        // Create dynamic VBO/VAO for batched rendering
        glGenVertexArrays(1, &VAO);
        glGenBuffers(1, &VBO);
        glBindVertexArray(VAO);
        glBindBuffer(GL_ARRAY_BUFFER, VBO);
        // position (2 floats) + color (4 floats)
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(2 * sizeof(float)));
        glEnableVertexAttribArray(1);
        glBindVertexArray(0);
    }

    void beginFrame() {
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(shaderProgram);
        float left   = -width + offsetX;
        float right  =  width + offsetX;
        float bottom = -height + offsetY;
        float top    =  height + offsetY;
        glm::mat4 proj = glm::ortho(left, right, bottom, top);
        glUniformMatrix4fv(projLoc, 1, GL_FALSE, glm::value_ptr(proj));
    }

    // Batch vertex data: each vertex = {x, y, r, g, b, a}
    void drawBatch(const std::vector<float>& verts, GLenum mode) {
        if (verts.empty()) return;
        glBindVertexArray(VAO);
        glBindBuffer(GL_ARRAY_BUFFER, VBO);
        glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(float), verts.data(), GL_DYNAMIC_DRAW);
        glDrawArrays(mode, 0, static_cast<GLsizei>(verts.size() / 6));
        glBindVertexArray(0);
    }
};
Engine engine;

struct BlackHole {
    glm::vec3 position;
    double mass;
    double r_s;

    BlackHole(glm::vec3 pos, double m) : position(pos), mass(m) {
        r_s = 2.0 * PHYS_G * mass / (PHYS_C * PHYS_C);
    }

    void draw() {
        const int segments = 100;
        std::vector<float> verts;
        verts.reserve((segments + 2) * 6);
        // center vertex
        verts.insert(verts.end(), {0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f});
        for (int i = 0; i <= segments; ++i) {
            float angle = 2.0f * static_cast<float>(M_PI) * i / segments;
            float x = static_cast<float>(r_s) * std::cos(angle);
            float y = static_cast<float>(r_s) * std::sin(angle);
            verts.insert(verts.end(), {x, y, 1.0f, 0.0f, 0.0f, 1.0f});
        }
        engine.drawBatch(verts, GL_TRIANGLE_FAN);
    }
};

BlackHole SagA(glm::vec3(0.0f), 8.54e36);

struct Ray {
    double x, y;
    double r, phi;
    double dr, dphi;
    std::vector<glm::vec2> trail;
    double E, L;

    Ray(glm::vec2 pos, glm::vec2 dir)
        : x(pos.x), y(pos.y),
          r(std::sqrt(pos.x * pos.x + pos.y * pos.y)),
          phi(std::atan2(pos.y, pos.x)),
          dr(0), dphi(0), E(0), L(0)
    {
        dr   = dir.x * std::cos(phi) + dir.y * std::sin(phi);
        dphi = (-dir.x * std::sin(phi) + dir.y * std::cos(phi)) / r;
        L = r * r * dphi;
        double f = 1.0 - SagA.r_s / r;
        double dt_dl = std::sqrt((dr * dr) / (f * f) + (r * r * dphi * dphi) / f);
        E = f * dt_dl;
        trail.push_back({static_cast<float>(x), static_cast<float>(y)});
    }

    void step(double dl, double rs) {
        if (r <= rs) return;
        rk4Step(*this, dl, rs);
        x = r * std::cos(phi);
        y = r * std::sin(phi);
        trail.push_back({static_cast<float>(x), static_cast<float>(y)});
    }
};

std::vector<Ray> rays;

// Draw all rays using modern pipeline
void drawRays(const std::vector<Ray>& allRays) {
    // 1) Draw current positions as points
    {
        std::vector<float> verts;
        verts.reserve(allRays.size() * 6);
        for (const auto& ray : allRays) {
            verts.insert(verts.end(), {
                static_cast<float>(ray.x), static_cast<float>(ray.y),
                1.0f, 0.0f, 0.0f, 1.0f
            });
        }
        glPointSize(2.0f);
        engine.drawBatch(verts, GL_POINTS);
    }

    // 2) Draw trails with alpha fade
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glLineWidth(1.0f);
    for (const auto& ray : allRays) {
        size_t N = ray.trail.size();
        if (N < 2) continue;
        std::vector<float> verts;
        verts.reserve(N * 6);
        for (size_t i = 0; i < N; ++i) {
            float alpha = static_cast<float>(i) / static_cast<float>(N - 1);
            alpha = std::max(alpha, 0.05f);
            verts.insert(verts.end(), {
                ray.trail[i].x, ray.trail[i].y,
                1.0f, 1.0f, 1.0f, alpha
            });
        }
        engine.drawBatch(verts, GL_LINE_STRIP);
    }
    glDisable(GL_BLEND);
}

void geodesicRHS(const Ray& ray, double rhs[4], double rs) {
    double r    = ray.r;
    double dr   = ray.dr;
    double dphi = ray.dphi;
    double Eval = ray.E;
    double f = 1.0 - rs / r;

    rhs[0] = dr;
    rhs[1] = dphi;

    double dt_dl = Eval / f;
    rhs[2] =
        -(rs / (2 * r * r)) * f * (dt_dl * dt_dl)
        + (rs / (2 * r * r * f)) * (dr * dr)
        + (r - rs) * (dphi * dphi);

    rhs[3] = -2.0 * dr * dphi / r;
}

void addState(const double a[4], const double b[4], double factor, double out[4]) {
    for (int i = 0; i < 4; i++)
        out[i] = a[i] + b[i] * factor;
}

void rk4Step(Ray& ray, double dl, double rs) {
    double y0[4] = {ray.r, ray.phi, ray.dr, ray.dphi};
    double k1[4], k2[4], k3[4], k4[4], temp[4];

    geodesicRHS(ray, k1, rs);
    addState(y0, k1, dl / 2.0, temp);
    Ray r2 = ray; r2.r = temp[0]; r2.phi = temp[1]; r2.dr = temp[2]; r2.dphi = temp[3];
    geodesicRHS(r2, k2, rs);

    addState(y0, k2, dl / 2.0, temp);
    Ray r3 = ray; r3.r = temp[0]; r3.phi = temp[1]; r3.dr = temp[2]; r3.dphi = temp[3];
    geodesicRHS(r3, k3, rs);

    addState(y0, k3, dl, temp);
    Ray r4 = ray; r4.r = temp[0]; r4.phi = temp[1]; r4.dr = temp[2]; r4.dphi = temp[3];
    geodesicRHS(r4, k4, rs);

    ray.r    += (dl / 6.0) * (k1[0] + 2 * k2[0] + 2 * k3[0] + k4[0]);
    ray.phi  += (dl / 6.0) * (k1[1] + 2 * k2[1] + 2 * k3[1] + k4[1]);
    ray.dr   += (dl / 6.0) * (k1[2] + 2 * k2[2] + 2 * k3[2] + k4[2]);
    ray.dphi += (dl / 6.0) * (k1[3] + 2 * k2[3] + 2 * k3[3] + k4[3]);
}

// Spawn rays via mouse click
void mouseCallback(GLFWwindow* window, int button, int action, int /*mods*/) {
    if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS) {
        double mx, my;
        glfwGetCursorPos(window, &mx, &my);
        // Convert screen coords to world coords
        float worldX = (static_cast<float>(mx) / engine.WIDTH - 0.5f) * 2.0f * engine.width + engine.offsetX;
        float worldY = -(static_cast<float>(my) / engine.HEIGHT - 0.5f) * 2.0f * engine.height + engine.offsetY;
        rays.emplace_back(glm::vec2(worldX, worldY), glm::vec2(PHYS_C, 0.0));
    }
}

int main() {
    glfwSetMouseButtonCallback(engine.window, mouseCallback);

    while (!glfwWindowShouldClose(engine.window)) {
        engine.beginFrame();
        SagA.draw();

        for (auto& ray : rays) {
            ray.step(1.0, SagA.r_s);
        }
        drawRays(rays);

        glfwSwapBuffers(engine.window);
        glfwPollEvents();
    }

    glDeleteVertexArrays(1, &engine.VAO);
    glDeleteBuffers(1, &engine.VBO);
    glDeleteProgram(engine.shaderProgram);
    glfwDestroyWindow(engine.window);
    glfwTerminate();
    return 0;
}