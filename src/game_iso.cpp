// =====================================================================
//  Jogo com Tilemap Isometrico (Diamond) - OpenGL / GLFW / GLEW
// ---------------------------------------------------------------------
//  O jogador anda sobre um mapa isometrico (em losangos), coleta todas
//  as moedas e evita a lava. O mapa, os objetos e o personagem sao
//  lidos do arquivo de texto "assets/map.txt".
//
//  O codigo esta dividido em 3 PARTES:
//    PARTE 1 - Motor grafico (OpenGL): texturas, shader e desenho.
//    PARTE 2 - Mapa e configuracao: leitura do arquivo map.txt.
//    PARTE 3 - Logica do jogo e loop principal (main).
// =====================================================================

#include <GL/glew.h>     // carrega as funcoes do OpenGL moderno
#include <GLFW/glfw3.h>  // cria a janela e captura teclado
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "stb_image.h"
#include "TileMap.h"
#include "DiamondView.h"

// #####################################################################
// ## PARTE 1 - MOTOR GRAFICO (OpenGL)                                 ##
// ## imagens em memoria, texturas, shader e funcoes de desenho        ##
// #####################################################################

// ---------------------------------------------------------------------
// Constantes do mundo e do tilemap (tamanho da janela e dos losangos)
// ---------------------------------------------------------------------
constexpr int   WORLD_WIDTH  = 800;     // largura da janela em pixels
constexpr int   WORLD_HEIGHT = 600;     // altura  da janela em pixels
constexpr float TILE_W       = 48.0f;   // largura do losango (tile) em pixels
constexpr float TILE_H       = 24.0f;   // altura  do losango (tile) em pixels
constexpr float MOVE_TIME    = 0.16f;   // segundos para andar de um tile ao outro
constexpr float FRAME_TIME   = 0.12f;   // segundos por quadro da animacao

// Uma cor RGBA (cada canal de 0 a 255).
struct Color {
    std::uint8_t r, g, b, a;
};

// ---------------------------------------------------------------------
// Imagem RGBA em memoria. Serve para "desenhar no codigo" texturas
// simples (a moeda e os banners) antes de manda-las para a GPU.
// ---------------------------------------------------------------------
struct Image {
    int width;
    int height;
    std::vector<std::uint8_t> pixels;   // 4 bytes (R,G,B,A) por pixel

    // Cria a imagem ja preenchida com uma cor (por padrao transparente).
    Image(int w, int h, Color fill = {0, 0, 0, 0})
        : width(w), height(h), pixels(static_cast<std::size_t>(w * h * 4), 0) {
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) setPixel(x, y, fill);
    }

    // Pinta um unico pixel (ignora se estiver fora da imagem).
    void setPixel(int x, int y, Color c) {
        if (x < 0 || x >= width || y < 0 || y >= height) return;
        const std::size_t i = static_cast<std::size_t>((y * width + x) * 4);
        pixels[i + 0] = c.r;
        pixels[i + 1] = c.g;
        pixels[i + 2] = c.b;
        pixels[i + 3] = c.a;
    }

    // Pinta um retangulo cheio.
    void rect(int x0, int y0, int w, int h, Color c) {
        for (int y = y0; y < y0 + h; ++y)
            for (int x = x0; x < x0 + w; ++x) setPixel(x, y, c);
    }

    // Pinta um circulo cheio (usado para desenhar a moeda).
    void fillCircle(float cx, float cy, float radius, Color c) {
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                const float dx = x + 0.5f - cx;
                const float dy = y + 0.5f - cy;
                if (dx * dx + dy * dy <= radius * radius) setPixel(x, y, c);
            }
    }
};

// ---------------------------------------------------------------------
// Textura OpenGL. Guarda o "id" da imagem que vive na placa de video.
// Libera sozinha a memoria da GPU quando deixa de ser usada (RAII).
// ---------------------------------------------------------------------
struct Texture {
    GLuint id = 0;
    int width = 0;
    int height = 0;

    Texture() = default;
    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;

    Texture(Texture&& o) noexcept : id(o.id), width(o.width), height(o.height) { o.id = 0; }
    Texture& operator=(Texture&& o) noexcept {
        if (this != &o) {
            release();
            id = o.id; width = o.width; height = o.height;
            o.id = 0;
        }
        return *this;
    }
    ~Texture() { release(); }
    void release() {
        if (id != 0) { glDeleteTextures(1, &id); id = 0; }
    }
};

// Envia os pixels (RGBA) para a GPU e devolve a textura criada.
Texture uploadTexture(int w, int h, const std::uint8_t* rgba) {
    Texture t;
    t.width = w;
    t.height = h;
    glGenTextures(1, &t.id);
    glBindTexture(GL_TEXTURE_2D, t.id);
    // GL_NEAREST = sem suavizacao, mantem o visual "pixelado"
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    return t;
}

// Versao que recebe diretamente uma Image desenhada no codigo.
Texture uploadTexture(const Image& img) {
    return uploadTexture(img.width, img.height, img.pixels.data());
}

std::string findAsset(const std::string& name);  // implementada mais abaixo

// Troca a sequencia de '#' do padrao pelo numero do quadro com zeros a
// esquerda. Ex.: ("heroi_###.png", 7) -> "heroi_007.png".
std::string frameName(const std::string& pattern, int index) {
    const auto p = pattern.find('#');
    if (p == std::string::npos) return pattern;
    auto q = p;
    while (q < pattern.size() && pattern[q] == '#') ++q;
    std::ostringstream os;
    os << std::setw(static_cast<int>(q - p)) << std::setfill('0') << index;
    return pattern.substr(0, p) + os.str() + pattern.substr(q);
}

// Carrega uma imagem de assets/ via stb_image. Lança erro se não encontrada.
Texture loadTexture(const std::string& relName) {
    const std::string path = findAsset(relName);
    int w = 0, h = 0, n = 0;
    unsigned char* data = stbi_load(path.c_str(), &w, &h, &n, 4);
    if (!data)
        throw std::runtime_error("Textura nao encontrada: " + path);
    Texture t = uploadTexture(w, h, data);
    stbi_image_free(data);
    return t;
}

// ---------------------------------------------------------------------
// Teclado: guarda quais teclas estao pressionadas neste momento.
// ---------------------------------------------------------------------
class Keys {
public:
    void set(int key, bool pressed) {   // marca tecla apertada/solta
        if (key >= 0 && key < static_cast<int>(state.size()))
            state[static_cast<std::size_t>(key)] = pressed;
    }
    bool down(int key) const {          // a tecla esta apertada agora?
        return key >= 0 && key < static_cast<int>(state.size()) &&
               state[static_cast<std::size_t>(key)];
    }
private:
    std::array<bool, 512> state{};
};

Keys gKeys;                  // estado global do teclado
bool gRestartPressed = false; // tecla R foi apertada (reiniciar)

// ---------------------------------------------------------------------
// Shaders: pequenos programas que rodam na GPU para desenhar.
// compileShader/createProgram so compilam o codigo GLSL e avisam erros.
// ---------------------------------------------------------------------
GLuint compileShader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = GL_FALSE;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE) {
        GLint len = 0;
        glGetShaderiv(s, GL_INFO_LOG_LENGTH, &len);
        std::string log(static_cast<std::size_t>(len), '\0');
        glGetShaderInfoLog(s, len, nullptr, log.data());
        glDeleteShader(s);
        throw std::runtime_error("Erro ao compilar shader: " + log);
    }
    return s;
}

GLuint createProgram(const char* vs, const char* fs) {
    GLuint v = compileShader(GL_VERTEX_SHADER, vs);
    GLuint f = compileShader(GL_FRAGMENT_SHADER, fs);
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = GL_FALSE;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (ok != GL_TRUE) {
        GLint len = 0;
        glGetProgramiv(p, GL_INFO_LOG_LENGTH, &len);
        std::string log(static_cast<std::size_t>(len), '\0');
        glGetProgramInfoLog(p, len, nullptr, log.data());
        glDeleteProgram(p);
        throw std::runtime_error("Erro ao linkar programa: " + log);
    }
    return p;
}

// ---------------------------------------------------------------------
// Renderer: sabe desenhar quads (retangulos) e losangos com textura.
// Tudo no jogo (tiles, moedas, personagem, HUD) e desenhado por aqui.
// ---------------------------------------------------------------------
class Renderer {
public:
    Renderer() {
        program = createProgram(kVertex, kFragment);  // compila o shader
        setupMeshes();    // cria as formas (retangulo e losango)
        cacheUniforms();  // guarda os "enderecos" das variaveis do shader
    }
    ~Renderer() {
        if (rectVbo) glDeleteBuffers(1, &rectVbo);
        if (rectVao) glDeleteVertexArrays(1, &rectVao);
        if (diamondVbo) glDeleteBuffers(1, &diamondVbo);
        if (diamondVao) glDeleteVertexArrays(1, &diamondVao);
        if (program) glDeleteProgram(program);
    }

    // Chamada uma vez por quadro, antes de desenhar a cena.
    void begin() const {
        glUseProgram(program);
        glActiveTexture(GL_TEXTURE0);
        glUniform1i(uTexture, 0);
        glUniform2f(uResolution, float(WORLD_WIDTH), float(WORLD_HEIGHT));
    }

    // Desenha um quad retangular usando a textura inteira
    void drawQuad(const Texture& tex, float cx, float cy, float w, float h,
                  float tintR = 1, float tintG = 1, float tintB = 1, float opacity = 1) const {
        draw(rectVao, tex, cx, cy, w, h, false, 0.0f, 0.0f, 1.0f, 1.0f, tintR, tintG, tintB, opacity);
    }

    // Desenha um tile em forma de losango 
    void drawDiamond(const Texture& tex, float cx, float cy, float w, float h,
                     float tintR = 1, float tintG = 1, float tintB = 1, float opacity = 1) const {
        draw(diamondVao, tex, cx, cy, w, h, false, 0.0f, 0.0f, 1.0f, 1.0f, tintR, tintG, tintB, opacity);
    }

    // Desenha um quadro (col,row) de uma spritesheet em grade.
    // Calcula que pedaco da textura usar (coordenadas UV) e desenha so ele.
    void drawSprite(const Texture& tex, float cx, float cy, float w, float h, bool flipH,
                    int col, int row, int cols, int rows, bool flipV) const {
        const float su = 1.0f / float(cols);   // largura de 1 quadro (0..1)
        const float sv = 1.0f / float(rows);   // altura  de 1 quadro (0..1)
        const float ou = col * su;             // deslocamento ate o quadro
        const float ov = flipV ? (1.0f - (row + 1) * sv) : (row * sv);
        draw(rectVao, tex, cx, cy, w, h, flipH, ou, ov, su, sv, 1, 1, 1, 1);
    }

private:
    GLuint program = 0;
    GLuint rectVao = 0, rectVbo = 0;
    GLuint diamondVao = 0, diamondVbo = 0;
    GLint uResolution = -1, uCenter = -1, uSize = -1, uTexture = -1;
    GLint uFlipH = -1, uUvOffset = -1, uUvScale = -1, uTint = -1;

    // Funcao interna: configura as variaveis do shader e manda desenhar.
    // (cx,cy)=centro na tela, (w,h)=tamanho, ou/ov/su/sv=pedaco da textura,
    // tr/tg/tb/ta=cor multiplicada (tint).
    void draw(GLuint vao, const Texture& tex, float cx, float cy, float w, float h, bool flipH,
              float ou, float ov, float su, float sv,
              float tr, float tg, float tb, float ta) const {
        glBindVertexArray(vao);
        glBindTexture(GL_TEXTURE_2D, tex.id);
        glUniform2f(uCenter, cx, cy);
        glUniform2f(uSize, w, h);
        glUniform1i(uFlipH, flipH ? 1 : 0);
        glUniform2f(uUvOffset, ou, ov);
        glUniform2f(uUvScale, su, sv);
        glUniform4f(uTint, tr, tg, tb, ta);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }

    GLuint makeMesh(const float* verts, std::size_t bytes) {
        GLuint vao, vbo;
        glGenVertexArrays(1, &vao);
        glGenBuffers(1, &vbo);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(bytes), verts, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
        lastVbo = vbo;
        return vao;
    }

    GLuint lastVbo = 0;

    void setupMeshes() {
        // quad retangular [-0.5,0.5]
        const float rect[] = {
            -0.5f, -0.5f, 0.0f, 0.0f,
             0.5f, -0.5f, 1.0f, 0.0f,
            -0.5f,  0.5f, 0.0f, 1.0f,
            -0.5f,  0.5f, 0.0f, 1.0f,
             0.5f, -0.5f, 1.0f, 0.0f,
             0.5f,  0.5f, 1.0f, 1.0f,
        };
        rectVao = makeMesh(rect, sizeof(rect));
        rectVbo = lastVbo;

        // losango: as 4 pontas recebem os 4 cantos da textura
        const float diamond[] = {
            0.0f, -0.5f, 0.0f, 0.0f,   // topo
            0.5f,  0.0f, 1.0f, 0.0f,   // direita
            0.0f,  0.5f, 1.0f, 1.0f,   // baixo
            0.0f, -0.5f, 0.0f, 0.0f,   // topo
            0.0f,  0.5f, 1.0f, 1.0f,   // baixo
           -0.5f,  0.0f, 0.0f, 1.0f,   // esquerda
        };
        diamondVao = makeMesh(diamond, sizeof(diamond));
        diamondVbo = lastVbo;
    }

    void cacheUniforms() {
        uResolution = glGetUniformLocation(program, "uResolution");
        uCenter     = glGetUniformLocation(program, "uCenter");
        uSize       = glGetUniformLocation(program, "uSize");
        uTexture    = glGetUniformLocation(program, "uTexture");
        uFlipH      = glGetUniformLocation(program, "uFlipH");
        uUvOffset   = glGetUniformLocation(program, "uUvOffset");
        uUvScale    = glGetUniformLocation(program, "uUvScale");
        uTint       = glGetUniformLocation(program, "uTint");
    }

    // Vertex shader: coloca cada vertice na tela e passa a coordenada da textura.
    static constexpr const char* kVertex = R"glsl(
#version 330 core
layout(location = 0) in vec2 aPosition;
layout(location = 1) in vec2 aTexCoord;
uniform vec2 uResolution;
uniform vec2 uCenter;
uniform vec2 uSize;
uniform vec2 uUvOffset;
uniform vec2 uUvScale;
out vec2 vTexCoord;
void main() {
    vec2 p = aPosition * uSize + uCenter;
    vec2 clip = (p / uResolution) * 2.0 - 1.0;
    clip.y = -clip.y;
    gl_Position = vec4(clip, 0.0, 1.0);
    vTexCoord = aTexCoord * uUvScale + uUvOffset;
}
)glsl";

    // Fragment shader: define a cor de cada pixel, lendo da textura.
    static constexpr const char* kFragment = R"glsl(
#version 330 core
uniform sampler2D uTexture;
uniform bool uFlipH;
uniform vec4 uTint;
uniform vec2 uUvOffset;
uniform vec2 uUvScale;
in vec2 vTexCoord;
out vec4 outColor;
void main() {
    vec2 uv = vTexCoord;
    if (uFlipH) uv.x = (uUvOffset.x * 2.0 + uUvScale.x) - uv.x; // espelha dentro do frame
    vec4 tex = texture(uTexture, uv);
    if (tex.a < 0.05) discard;
    outColor = vec4(tex.rgb * uTint.rgb, tex.a * uTint.a);
}
)glsl";
};

// #####################################################################
// ## PARTE 2 - MAPA E CONFIGURACAO                                    ##
// ## le o arquivo assets/map.txt: tiles, layout, objetos e sprite     ##
// #####################################################################

// Procura um arquivo dentro de "assets/" testando alguns caminhos
// (a pasta pode estar ao lado do .exe ou um/dois niveis acima).
std::string findAsset(const std::string& name) {
    const char* prefixes[] = {"assets/", "../assets/", "../../assets/", ""};
    for (const char* p : prefixes) {
        std::string path = std::string(p) + name;
        std::ifstream f(path.c_str());
        if (f.good()) return path;
    }
    return "assets/" + name;
}

// ---------------------------------------------------------------------
// Estruturas que guardam o que foi lido do arquivo de configuracao.
// ---------------------------------------------------------------------

// Um tipo de tile: se da pra andar nele e qual imagem usar.
struct TileType {
    bool        walkable = true;
    std::string texFile;   // imagem do tile (losango)
};

// Uma moeda no mapa (posicao e se ja foi coletada).
struct Coin {
    int row, col;
    bool collected = false;
};

// Tudo o que o arquivo map.txt define.
struct GameConfig {
    int width = 0;                            // largura do mapa (em tiles)
    int height = 0;                           // altura  do mapa (em tiles)
    std::vector<TileType> tileTypes;          // tipos de tile (TILESET)
    std::unordered_map<char, int> symbolToId; // simbolo do mapa -> indice do tipo
    std::vector<int> layout;                  // o desenho do mapa (LAYOUT)

    int startRow = 0, startCol = 0;           // onde o jogador comeca
    bool hasGoal = false;
    int goalRow = 0, goalCol = 0;             // tile do objetivo (bandeira)
    std::vector<Coin> coins;                  // moedas a coletar
    std::vector<std::pair<int, int>> lava;    // tiles de lava (perigo)

    // imagens dos objetos
    std::string goalFile = "tiles/Top-Down Simple Summer_Prop - Flag.png"; // objetivo
    std::string lavaFile = "tiles/red.png";                                 // lava

    // configuracao do personagem (SPRITE)
    std::string spriteFile = "character.png";
    int spriteCols = 4, spriteRows = 4;       // grade da spritesheet
    int spriteFrameCount = 0;                 // >0: sequencia de arquivos
    float drawW = 48.0f, drawH = 64.0f;       // tamanho na tela
    bool flipV = false;
};

// Remove espacos em branco do inicio e do fim de um texto.
static std::string trim(const std::string& s) {
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    const auto b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Le o arquivo map.txt linha por linha. O arquivo e dividido em secoes
// (TILESET, LAYOUT, OBJECTS, SPRITE, ASSETS); guardamos em qual secao
// estamos e interpretamos cada linha de acordo.
GameConfig parseConfig(const std::string& path) {
    std::ifstream file(path);
    if (!file.good())
        throw std::runtime_error("Nao foi possivel abrir o mapa: " + path);

    GameConfig cfg;
    enum Section { NONE, TILESET, LAYOUT, OBJECTS, SPRITE, ASSETS } sec = NONE;
    std::vector<std::string> layoutRows;  // linhas do desenho do mapa

    std::string raw;
    while (std::getline(file, raw)) {
        // remove comentário: '#' no início da linha ou precedido por espaço
        for (std::size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '#' && (i == 0 || raw[i - 1] == ' ' || raw[i - 1] == '\t')) {
                raw = raw.substr(0, i);
                break;
            }
        }
        const std::string line = trim(raw);
        if (line.empty()) continue;

        if (sec == LAYOUT && line != "END") {
            layoutRows.push_back(line);
            continue;
        }

        std::istringstream ss(line);
        std::string tok;
        ss >> tok;   // primeira palavra da linha (comando ou nome de secao)

        if (tok == "WIDTH")        { ss >> cfg.width; }
        else if (tok == "HEIGHT")  { ss >> cfg.height; }
        else if (tok == "TILESET") { sec = TILESET; }
        else if (tok == "LAYOUT")  { sec = LAYOUT; }
        else if (tok == "OBJECTS") { sec = OBJECTS; }
        else if (tok == "SPRITE")  { sec = SPRITE; }
        else if (tok == "ASSETS")  { sec = ASSETS; }
        else if (tok == "END")     { sec = NONE; }
        else if (sec == ASSETS) {
            // resto da linha = nome do arquivo
            std::string rest;
            std::getline(ss, rest);
            rest = trim(rest);
            if (tok == "GOAL")      cfg.goalFile = rest;
            else if (tok == "LAVA") cfg.lavaFile = rest;
        }
        else if (sec == TILESET) {
            TileType t;
            int walk = 1;
            ss >> walk >> t.texFile;
            t.walkable = (walk != 0);
            const char symbol = tok[0];
            cfg.symbolToId[symbol] = static_cast<int>(cfg.tileTypes.size());
            cfg.tileTypes.push_back(t);
        }
        else if (sec == OBJECTS) {
            int r, c;
            ss >> r >> c;
            if (tok == "START")      { cfg.startRow = r; cfg.startCol = c; }
            else if (tok == "GOAL")  { cfg.hasGoal = true; cfg.goalRow = r; cfg.goalCol = c; }
            else if (tok == "COIN")  { cfg.coins.push_back({r, c, false}); }
            else if (tok == "LAVA")  { cfg.lava.push_back({r, c}); }
        }
        else if (sec == SPRITE) {
            if (tok == "FILE")        { std::string rest; std::getline(ss, rest); cfg.spriteFile = trim(rest); }
            else if (tok == "COLS")   { ss >> cfg.spriteCols; }
            else if (tok == "ROWS")   { ss >> cfg.spriteRows; }
            else if (tok == "FRAMES") { ss >> cfg.spriteFrameCount; }
            else if (tok == "DRAW_W") { ss >> cfg.drawW; }
            else if (tok == "DRAW_H") { ss >> cfg.drawH; }
            else if (tok == "FLIP_V") { int v; ss >> v; cfg.flipV = (v != 0); }
        }
    }

    // confere se o desenho do mapa bate com WIDTH x HEIGHT e converte
    // cada simbolo (ex.: 'G', 'W') no indice do tipo de tile.
    if (cfg.width <= 0 || cfg.height <= 0)
        throw std::runtime_error("WIDTH/HEIGHT invalidos no mapa.");
    if (static_cast<int>(layoutRows.size()) != cfg.height)
        throw std::runtime_error("LAYOUT tem " + std::to_string(layoutRows.size()) +
                                 " linhas, esperado " + std::to_string(cfg.height) + ".");

    cfg.layout.resize(static_cast<std::size_t>(cfg.width * cfg.height));
    for (int r = 0; r < cfg.height; ++r) {
        const std::string& row = layoutRows[static_cast<std::size_t>(r)];
        if (static_cast<int>(row.size()) != cfg.width)
            throw std::runtime_error("Linha " + std::to_string(r) + " do LAYOUT tem largura " +
                                     std::to_string(row.size()) + ", esperado " +
                                     std::to_string(cfg.width) + ".");
        for (int c = 0; c < cfg.width; ++c) {
            const char symbol = row[static_cast<std::size_t>(c)];
            const auto it = cfg.symbolToId.find(symbol);
            if (it == cfg.symbolToId.end())
                throw std::runtime_error(std::string("Simbolo desconhecido no LAYOUT: '") +
                                         symbol + "' (defina-o no TILESET).");
            cfg.layout[static_cast<std::size_t>(r * cfg.width + c)] = it->second;
        }
    }
    return cfg;
}

// Desenha a textura da moeda no codigo (circulo dourado com brilho).
Texture makeCoinTexture() {
    Image img(24, 24);
    img.fillCircle(12, 12, 10, {120, 90, 10, 255});
    img.fillCircle(12, 12, 8.5f, {235, 200, 40, 255});
    img.fillCircle(12, 12, 5.0f, {255, 235, 120, 255});
    img.rect(9, 6, 3, 12, {255, 250, 200, 255});
    return uploadTexture(img);
}

// #####################################################################
// ## PARTE 3 - LOGICA DO JOGO E LOOP PRINCIPAL                        ##
// ## personagem, movimento, colisoes, desenho da cena e main()        ##
// #####################################################################

// Situacao atual da partida.
enum class GameState { Playing, Won, Dead };

// Guarda todo o estado do jogo enquanto ele roda.
struct Game {
    GameConfig cfg;     // dados lidos do arquivo
    TileMap tilemap;    // grade de tiles (classe auxiliar)
    DiamondView view;   // converte (linha,coluna) <-> posicao na tela

    std::vector<Coin> coins;       // moedas (com o estado "coletada")

    // --- personagem ---
    int col = 0, row = 0;          // tile onde esta
    int targetCol = 0, targetRow = 0; // tile para onde esta andando
    float curX = 0, curY = 0;      // posicao atual na tela (pixels)
    float fromX = 0, fromY = 0;    // de onde saiu (para a animacao do passo)
    float toX = 0, toY = 0;        // para onde vai
    float moveT = 0.0f;            // progresso do passo (0 a 1)
    bool moving = false;           // esta andando entre dois tiles?
    bool flipH = false;            // espelhar o sprite (indo para a esquerda)
    int  facing = 0;               // direcao do sprite: 0=baixo 1=esq 2=dir 3=cima
    int  frame = 0;                // quadro atual da animacao
    float frameTimer = 0.0f;       // tempo acumulado para trocar de quadro

    int collected = 0;             // moedas coletadas
    int totalCoins = 0;            // total de moedas
    GameState state = GameState::Playing;
    float deathFlash = 0.0f;

    float originX = 0, originY = 0; // canto do mapa na tela (para centralizar)

    // Monta o jogo a partir da configuracao lida do arquivo.
    Game(const GameConfig& c)
        : cfg(c), tilemap(c.width, c.height, 0) {
        originX = WORLD_WIDTH * 0.5f;
        originY = WORLD_HEIGHT * 0.5f - (c.height + c.width - 2) * (TILE_H * 0.25f);
        for (int r = 0; r < c.height; ++r)
            for (int cc = 0; cc < c.width; ++cc)
                tilemap.setTile(cc, r, static_cast<unsigned char>(c.layout[r * c.width + cc]));
        reset();
    }

    // Reinicia a fase (no comeco e ao apertar R).
    void reset() {
        coins = cfg.coins;
        totalCoins = static_cast<int>(coins.size());
        collected = 0;
        col = cfg.startCol;
        row = cfg.startRow;
        targetCol = col;
        targetRow = row;
        moving = false;
        moveT = 0.0f;
        frame = 0;
        facing = 0;
        state = GameState::Playing;
        deathFlash = 0.0f;
        tileCenter(col, row, curX, curY);
    }

    // Calcula a posicao na tela (em pixels) do centro de um tile.
    void tileCenter(int c, int r, float& sx, float& sy) const {
        float tx, ty;
        view.computeDrawPosition(c, r, TILE_W, TILE_H, tx, ty);
        sx = originX + tx;
        sy = originY + ty;
    }

    // O tile (c,r) esta dentro do mapa?
    bool inBounds(int c, int r) const {
        return c >= 0 && c < cfg.width && r >= 0 && r < cfg.height;
    }

    // Indice do tipo de tile naquela posicao.
    int tileAt(int c, int r) const {
        return const_cast<TileMap&>(tilemap).getTile(c, r);
    }

    // Da pra andar nesse tile? (dentro do mapa e marcado como caminhavel)
    bool walkable(int c, int r) const {
        if (!inBounds(c, r)) return false;
        const int id = tileAt(c, r);
        return cfg.tileTypes[static_cast<std::size_t>(id)].walkable;
    }

};

// Le o teclado e devolve a direcao desejada (uma das 8 do DiamondView).
// Teclas opostas/combinadas viram diagonais. Retorna 0 se nada apertado.
int desiredDirection() {
    const bool up    = gKeys.down(GLFW_KEY_W) || gKeys.down(GLFW_KEY_UP);
    const bool down  = gKeys.down(GLFW_KEY_S) || gKeys.down(GLFW_KEY_DOWN);
    const bool left  = gKeys.down(GLFW_KEY_A) || gKeys.down(GLFW_KEY_LEFT);
    const bool right = gKeys.down(GLFW_KEY_D) || gKeys.down(GLFW_KEY_RIGHT);

    if (up && right)   return DIRECTION_NORTHEAST;
    if (up && left)    return DIRECTION_NORTHWEST;
    if (down && right) return DIRECTION_SOUTHEAST;
    if (down && left)  return DIRECTION_SOUTHWEST;
    if (up)            return DIRECTION_NORTH;
    if (down)          return DIRECTION_SOUTH;
    if (right)         return DIRECTION_EAST;
    if (left)          return DIRECTION_WEST;
    return 0;
}

// A partir da direcao, escolhe a linha do sprite e se deve espelhar.
void facingFromDirection(int dir, int& facing, bool& flipH) {
    // espelha horizontalmente ao ir para a esquerda
    flipH = (dir == DIRECTION_WEST || dir == DIRECTION_NORTHWEST || dir == DIRECTION_SOUTHWEST);
    switch (dir) {
        case DIRECTION_NORTH:                            facing = 3; break;
        case DIRECTION_SOUTH:                            facing = 0; break;
        case DIRECTION_EAST:                             facing = 2; break;
        case DIRECTION_WEST:                             facing = 1; break;
        case DIRECTION_NORTHEAST: case DIRECTION_SOUTHEAST: facing = 2; break;
        case DIRECTION_NORTHWEST: case DIRECTION_SOUTHWEST: facing = 1; break;
        default: break;
    }
}

// Tenta iniciar um passo: olha a tecla, calcula o tile vizinho e, se for
// caminhavel, comeca a animacao de andar de um centro de tile ao outro.
void tryStartMove(Game& g) {
    const int dir = desiredDirection();
    if (dir == 0) return;                   // nenhuma tecla de movimento

    int c = g.col, r = g.row;
    g.view.computeTileWalking(c, r, dir);   // descobre o tile vizinho (isometrico)
    facingFromDirection(dir, g.facing, g.flipH);
    if (g.facing >= g.cfg.spriteRows) g.facing = 0;

    if (!g.walkable(c, r)) return;          // fora do mapa ou tile bloqueado

    g.targetCol = c;
    g.targetRow = r;
    g.fromX = g.curX;
    g.fromY = g.curY;
    g.tileCenter(c, r, g.toX, g.toY);
    g.moveT = 0.0f;
    g.moving = true;
}

// Chamada quando o personagem chega ao centro do tile de destino.
// Verifica lava (morte), coleta moeda e checa a vitoria.
void resolveArrival(Game& g) {
    g.col = g.targetCol;
    g.row = g.targetRow;

    // pisou na lava? morre
    for (const auto& l : g.cfg.lava) {
        if (l.first == g.row && l.second == g.col) {
            g.state = GameState::Dead;
            g.deathFlash = 1.0f;
            return;
        }
    }

    // tem moeda aqui? coleta
    for (auto& coin : g.coins) {
        if (!coin.collected && coin.row == g.row && coin.col == g.col) {
            coin.collected = true;
            ++g.collected;
        }
    }

    // coletou todas? venceu
    if (g.totalCoins > 0 && g.collected >= g.totalCoins)
        g.state = GameState::Won;
}

// Atualiza o jogo a cada quadro: avanca o passo e a animacao, ou comeca
// um novo passo se uma tecla estiver pressionada. dt = tempo desde o ultimo quadro.
void updateGame(Game& g, float dt) {
    if (g.deathFlash > 0.0f) g.deathFlash = std::max(0.0f, g.deathFlash - dt * 2.0f);

    if (g.state != GameState::Playing) {
        if (gRestartPressed) { g.reset(); gRestartPressed = false; }
        return;
    }
    gRestartPressed = false;

    if (g.moving) {
        g.moveT += dt / MOVE_TIME;
        if (g.moveT >= 1.0f) {
            g.moveT = 1.0f;
            g.curX = g.toX;
            g.curY = g.toY;
            g.moving = false;
            resolveArrival(g);
        } else {
            g.curX = g.fromX + (g.toX - g.fromX) * g.moveT;
            g.curY = g.fromY + (g.toY - g.fromY) * g.moveT;
        }
        // animação de caminhada
        const int animLen = g.cfg.spriteFrameCount > 0 ? g.cfg.spriteFrameCount : g.cfg.spriteCols;
        g.frameTimer += dt;
        if (g.frameTimer >= FRAME_TIME) {
            g.frameTimer -= FRAME_TIME;
            g.frame = (g.frame + 1) % std::max(1, animLen);
        }
    } else if (g.state == GameState::Playing) {
        tryStartMove(g);
        if (!g.moving) { g.frame = 0; g.frameTimer = 0.0f; }
    }
}

// ---------------------------------------------------------------------
// Desenho da cena (chamado a cada quadro)
// ---------------------------------------------------------------------

// Desenha um objeto "em pe" (a bandeira) apoiado no centro do tile,
// mantendo a proporcao original da imagem.
static void drawBillboard(const Renderer& rnd, const Texture& tex, float sx, float sy, float targetH) {
    const float aspect = (tex.height > 0) ? float(tex.width) / float(tex.height) : 1.0f;
    const float h = targetH;
    const float w = h * aspect;
    rnd.drawQuad(tex, sx, sy - h * 0.5f + TILE_H * 0.30f, w, h);
}

// Desenha o mapa e tudo que esta nele, na ordem certa (de tras pra frente).
void renderGame(const Renderer& rnd, const Game& g,
                const std::vector<Texture>& tileTex,
                const Texture& coinTex, const Texture& lavaTex, const Texture& goalTex,
                const Texture& sprite, const std::vector<Texture>& spriteFrames) {
    // 1) tiles, do fundo para a frente (soma linha+coluna define a ordem)
    for (int sum = 0; sum <= g.cfg.width + g.cfg.height - 2; ++sum) {
        for (int r = 0; r < g.cfg.height; ++r) {
            const int c = sum - r;
            if (c < 0 || c >= g.cfg.width) continue;
            float sx, sy;
            g.tileCenter(c, r, sx, sy);
            const int id = g.tileAt(c, r);
            rnd.drawDiamond(tileTex[static_cast<std::size_t>(id)], sx, sy, TILE_W, TILE_H);
        }
    }

    // 2) lava 
    for (const auto& l : g.cfg.lava) {
        float sx, sy;
        g.tileCenter(l.second, l.first, sx, sy);
        rnd.drawDiamond(lavaTex, sx, sy, TILE_W, TILE_H);
    }

    // 3) objetivo 
    if (g.cfg.hasGoal) {
        float sx, sy;
        g.tileCenter(g.cfg.goalCol, g.cfg.goalRow, sx, sy);
        drawBillboard(rnd, goalTex, sx, sy, TILE_H * 2.2f);
    }

    // 4) moedas
    for (const auto& coin : g.coins) {
        if (coin.collected) continue;
        float sx, sy;
        g.tileCenter(coin.col, coin.row, sx, sy);
        rnd.drawQuad(coinTex, sx, sy - 8.0f, 20.0f, 20.0f);
    }

    // 5) personagem 
    const float px = g.curX;
    const float py = g.curY - g.cfg.drawH * 0.5f + TILE_H * 0.25f;
    if (!spriteFrames.empty()) {
        // sequência de arquivos: cada quadro é uma textura inteira
        const int f = g.frame % static_cast<int>(spriteFrames.size());
        rnd.drawSprite(spriteFrames[static_cast<std::size_t>(f)], px, py,
                       g.cfg.drawW, g.cfg.drawH, g.flipH, 0, 0, 1, 1, g.cfg.flipV);
    } else {
        // spritesheet em grade
        rnd.drawSprite(sprite, px, py, g.cfg.drawW, g.cfg.drawH, g.flipH,
                       g.frame, g.facing, g.cfg.spriteCols, g.cfg.spriteRows, g.cfg.flipV);
    }
}

// Desenha a interface (HUD): uma fileira de moedas (as coletadas ficam
// acesas) e o banner de vitoria ou de morte no centro da tela.
void renderHud(const Renderer& rnd, const Game& g, const Texture& coinTex,
               const Texture& bannerWin, const Texture& bannerDead) {
    const float startX = 20.0f;
    const float y = 24.0f;
    for (int i = 0; i < g.totalCoins; ++i) {
        const float x = startX + i * 22.0f;
        const float tint = (i < g.collected) ? 1.0f : 0.25f;  // acesa ou apagada
        rnd.drawQuad(coinTex, x, y, 18.0f, 18.0f, tint, tint, tint);
    }
    if (g.state == GameState::Won)
        rnd.drawQuad(bannerWin, WORLD_WIDTH * 0.5f, WORLD_HEIGHT * 0.5f, 360.0f, 90.0f);
    else if (g.state == GameState::Dead)
        rnd.drawQuad(bannerDead, WORLD_WIDTH * 0.5f, WORLD_HEIGHT * 0.5f, 360.0f, 90.0f);
}

// Desenha no codigo a textura de um banner (moldura colorida).
Texture makeBanner(Color c) {
    Image img(360, 90, {0, 0, 0, 200});
    img.rect(0, 0, 360, 6, c);
    img.rect(0, 84, 360, 6, c);
    img.rect(0, 0, 6, 90, c);
    img.rect(354, 0, 6, 90, c);
    img.rect(20, 38, 320, 14, c);  // barra central
    return uploadTexture(img);
}

// ---------------------------------------------------------------------
// Callbacks do GLFW (a janela chama estas funcoes quando algo acontece)
// ---------------------------------------------------------------------

// Chamada quando uma tecla e apertada ou solta.
void keyCallback(GLFWwindow* window, int key, int, int action, int) {
    if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS) {
        glfwSetWindowShouldClose(window, GLFW_TRUE);  // ESC fecha o jogo
        return;
    }
    if (key == GLFW_KEY_R && action == GLFW_PRESS) gRestartPressed = true;
    if (action == GLFW_PRESS)   gKeys.set(key, true);
    if (action == GLFW_RELEASE) gKeys.set(key, false);
}

// Chamada quando a janela muda de tamanho: mantem a proporcao da tela.
void framebufferSizeCallback(GLFWwindow*, int width, int height) {
    const float target = float(WORLD_WIDTH) / float(WORLD_HEIGHT);
    int vw = width;
    int vh = static_cast<int>(std::round(width / target));
    if (vh > height) {
        vh = height;
        vw = static_cast<int>(std::round(height * target));
    }
    glViewport((width - vw) / 2, (height - vh) / 2, vw, vh);
}

// ---------------------------------------------------------------------
// main: prepara janela/OpenGL, carrega o jogo e roda o loop principal.
// ---------------------------------------------------------------------
int main() {
    try {
        // 1) inicia a biblioteca de janela e pede um contexto OpenGL 3.3
        if (!glfwInit()) throw std::runtime_error("Falha ao iniciar GLFW.");

        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

        GLFWwindow* window =
            glfwCreateWindow(WORLD_WIDTH, WORLD_HEIGHT, "Tilemap Isometrico - Diamond", nullptr, nullptr);
        if (!window) { glfwTerminate(); throw std::runtime_error("Falha ao criar janela."); }

        glfwMakeContextCurrent(window);
        glfwSetKeyCallback(window, keyCallback);
        glfwSetFramebufferSizeCallback(window, framebufferSizeCallback);
        glfwSwapInterval(1);

        glewExperimental = GL_TRUE;
        if (glewInit() != GLEW_OK) {
            glfwDestroyWindow(window);
            glfwTerminate();
            throw std::runtime_error("Falha ao iniciar GLEW.");
        }

        // liga a transparencia (para os PNGs com fundo transparente)
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        int fbW = 0, fbH = 0;
        glfwGetFramebufferSize(window, &fbW, &fbH);
        framebufferSizeCallback(window, fbW, fbH);

        // 2) le o arquivo de mapa e monta o estado do jogo
        const std::string mapPath = findAsset("map.txt");
        GameConfig cfg = parseConfig(mapPath);
        std::cout << "Mapa carregado: " << mapPath << " (" << cfg.width << "x" << cfg.height
                  << ", " << cfg.coins.size() << " moedas)\n";

        Renderer renderer;
        Game game(cfg);

        // texturas de tile (losango) carregadas dos PNGs
        std::vector<Texture> tileTex;
        tileTex.reserve(cfg.tileTypes.size());
        for (const TileType& t : cfg.tileTypes)
            tileTex.push_back(loadTexture(t.texFile));

        // texturas
        Texture goalTex = loadTexture(cfg.goalFile);
        Texture lavaTex = loadTexture(cfg.lavaFile);
        Texture coinTex = makeCoinTexture();
        Texture bannerWin  = makeBanner({90, 230, 120, 255});
        Texture bannerDead = makeBanner({230, 80, 80, 255});

        // personagem: ou uma sequencia de imagens (FRAMES) ou uma spritesheet
        Texture sprite;
        std::vector<Texture> spriteFrames;
        if (cfg.spriteFrameCount > 0) {
            // carrega cada quadro (ex.: ..._000.png, ..._001.png, ...)
            for (int i = 0; i < cfg.spriteFrameCount; ++i)
                spriteFrames.push_back(loadTexture(frameName(cfg.spriteFile, i)));
            std::cout << "Personagem: " << spriteFrames.size() << " quadros de '"
                      << cfg.spriteFile << "'\n";
        } else {
            sprite = loadTexture(cfg.spriteFile);
            std::cout << "Spritesheet: " << findAsset(cfg.spriteFile) << "\n";
        }

        std::cout << "Controles: WASD/setas = mover (8 direcoes) | R = reiniciar | ESC = sair\n";

        // 3) LOOP PRINCIPAL: repete ate fechar a janela
        double last = glfwGetTime();
        std::string lastTitle;
        while (!glfwWindowShouldClose(window)) {
            const double now = glfwGetTime();
            const float dt = std::min(float(now - last), 0.05f); // tempo do quadro
            last = now;

            glfwPollEvents();        // processa teclado/janela
            updateGame(game, dt);    // atualiza a logica do jogo

            // HUD
            std::string title = "Tilemap Isometrico  |  Moedas " +
                                 std::to_string(game.collected) + "/" +
                                 std::to_string(game.totalCoins);
            if (game.state == GameState::Won)  title += "  |  VITORIA! (R reinicia)";
            if (game.state == GameState::Dead) title += "  |  MORREU na lava! (R reinicia)";
            if (title != lastTitle) { glfwSetWindowTitle(window, title.c_str()); lastTitle = title; }

            // limpa a tela e desenha tudo
            glClearColor(0.07f, 0.09f, 0.12f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);

            renderer.begin();
            renderGame(renderer, game, tileTex, coinTex, lavaTex, goalTex, sprite, spriteFrames);
            renderHud(renderer, game, coinTex, bannerWin, bannerDead);

            glfwSwapBuffers(window);  // mostra o quadro pronto
        }

        glfwDestroyWindow(window);
        glfwTerminate();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Erro: " << e.what() << '\n';
        glfwTerminate();
        return 1;
    }
}
