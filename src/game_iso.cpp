// =====================================================================
//  Jogo com Tilemap Isometrico (Diamond) - OpenGL / GLFW / GLAD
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

#include <glad/glad.h>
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

using namespace std;

// #####################################################################
// ## PARTE 1 - MOTOR GRAFICO (OpenGL)                                 ##
// ## imagens em memoria, texturas, shader e funcoes de desenho        ##
// #####################################################################

// ---------------------------------------------------------------------
// Constantes do mundo e do tilemap (tamanho da janela e dos losangos)
// ---------------------------------------------------------------------
constexpr int   LARGURA_MUNDO   = 800;     // largura da janela em pixels
constexpr int   ALTURA_MUNDO    = 600;     // altura  da janela em pixels
constexpr float TILE_LARGURA    = 48.0f;   // largura do losango (tile) em pixels
constexpr float TILE_ALTURA     = 24.0f;   // altura  do losango (tile) em pixels
constexpr float TEMPO_MOVIMENTO = 0.16f;   // segundos para andar de um tile ao outro
constexpr float TEMPO_QUADRO    = 0.12f;   // segundos por quadro da animacao

// Uma cor RGBA (cada canal de 0 a 255).
struct Cor {
    uint8_t vermelho, verde, azul, alfa;
};

// ---------------------------------------------------------------------
// Imagem RGBA em memoria. Serve para "desenhar no codigo" texturas
// simples (a moeda e os banners) antes de manda-las para a GPU.
// ---------------------------------------------------------------------
struct Imagem {
    int largura;
    int altura;
    vector<uint8_t> pixels;   // 4 bytes (R,G,B,A) por pixel

    // Cria a imagem ja preenchida com uma cor (por padrao transparente).
    Imagem(int l, int a, Cor preenchimento = {0, 0, 0, 0})
        : largura(l), altura(a), pixels(static_cast<size_t>(l * a * 4), 0) {
        for (int y = 0; y < altura; ++y)
            for (int x = 0; x < largura; ++x) definirPixel(x, y, preenchimento);
    }

    // Pinta um unico pixel (ignora se estiver fora da imagem).
    void definirPixel(int x, int y, Cor c) {
        if (x < 0 || x >= largura || y < 0 || y >= altura) return;
        const size_t i = static_cast<size_t>((y * largura + x) * 4);
        pixels[i + 0] = c.vermelho;
        pixels[i + 1] = c.verde;
        pixels[i + 2] = c.azul;
        pixels[i + 3] = c.alfa;
    }

    // Pinta um retangulo cheio.
    void retangulo(int x0, int y0, int l, int a, Cor c) {
        for (int y = y0; y < y0 + a; ++y)
            for (int x = x0; x < x0 + l; ++x) definirPixel(x, y, c);
    }

    // Pinta um circulo cheio (usado para desenhar a moeda).
    void preencherCirculo(float cx, float cy, float raio, Cor c) {
        for (int y = 0; y < altura; ++y)
            for (int x = 0; x < largura; ++x) {
                const float dx = x + 0.5f - cx;
                const float dy = y + 0.5f - cy;
                if (dx * dx + dy * dy <= raio * raio) definirPixel(x, y, c);
            }
    }
};

// ---------------------------------------------------------------------
// Textura OpenGL. Guarda o "id" da imagem que vive na placa de video.
// Libera sozinha a memoria da GPU quando deixa de ser usada (RAII).
// ---------------------------------------------------------------------
struct Textura {
    GLuint id = 0;
    int largura = 0;
    int altura = 0;

    Textura() = default;
    Textura(const Textura&) = delete;
    Textura& operator=(const Textura&) = delete;

    Textura(Textura&& o) noexcept : id(o.id), largura(o.largura), altura(o.altura) { o.id = 0; }
    Textura& operator=(Textura&& o) noexcept {
        if (this != &o) {
            liberar();
            id = o.id; largura = o.largura; altura = o.altura;
            o.id = 0;
        }
        return *this;
    }
    ~Textura() { liberar(); }
    void liberar() {
        if (id != 0) { glDeleteTextures(1, &id); id = 0; }
    }
};

// Envia os pixels (RGBA) para a GPU e devolve a textura criada.
Textura enviarTextura(int l, int a, const uint8_t* rgba) {
    Textura t;
    t.largura = l;
    t.altura = a;
    glGenTextures(1, &t.id);
    glBindTexture(GL_TEXTURE_2D, t.id);
    // GL_NEAREST = sem suavizacao, mantem o visual "pixelado"
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, l, a, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    return t;
}

// Versao que recebe diretamente uma Imagem desenhada no codigo.
Textura enviarTextura(const Imagem& img) {
    return enviarTextura(img.largura, img.altura, img.pixels.data());
}

string localizarRecurso(const string& nome);  // implementada mais abaixo

// Troca a sequencia de '#' do padrao pelo numero do quadro.
string nomeQuadro(const string& padrao, int indice) {
    const auto p = padrao.find('#');
    if (p == string::npos) return padrao;
    auto q = p;
    while (q < padrao.size() && padrao[q] == '#') ++q;
    ostringstream os;
    os << setw(static_cast<int>(q - p)) << setfill('0') << indice;
    return padrao.substr(0, p) + os.str() + padrao.substr(q);
}

// Carrega uma imagem de assets/ via stb_image.
Textura carregarTextura(const string& nomeRelativo) {
    const string caminho = localizarRecurso(nomeRelativo);
    int l = 0, a = 0, n = 0;
    unsigned char* dados = stbi_load(caminho.c_str(), &l, &a, &n, 4);
    if (!dados)
        throw runtime_error("Textura nao encontrada: " + caminho);
    Textura t = enviarTextura(l, a, dados);
    stbi_image_free(dados);
    return t;
}

// ---------------------------------------------------------------------
// Teclado: guarda quais teclas estao pressionadas neste momento.
// ---------------------------------------------------------------------
class Teclado {
public:
    void definir(int tecla, bool apertada) {   // marca tecla apertada/solta
        if (tecla >= 0 && tecla < static_cast<int>(estado.size()))
            estado[static_cast<size_t>(tecla)] = apertada;
    }
    bool pressionada(int tecla) const {         // a tecla esta apertada agora?
        return tecla >= 0 && tecla < static_cast<int>(estado.size()) &&
               estado[static_cast<size_t>(tecla)];
    }
private:
    array<bool, 512> estado{};
};

Teclado gTeclado;                   // estado global do teclado
bool gReiniciarPressionado = false; // tecla R foi apertada (reiniciar)

// ---------------------------------------------------------------------
// Shaders: pequenos programas que rodam na GPU para desenhar.
// compilarShader/criarPrograma so compilam o codigo GLSL e avisam erros.
// ---------------------------------------------------------------------
GLuint compilarShader(GLenum tipo, const char* fonte) {
    GLuint s = glCreateShader(tipo);
    glShaderSource(s, 1, &fonte, nullptr);
    glCompileShader(s);
    GLint ok = GL_FALSE;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE) {
        GLint tam = 0;
        glGetShaderiv(s, GL_INFO_LOG_LENGTH, &tam);
        string registro(static_cast<size_t>(tam), '\0');
        glGetShaderInfoLog(s, tam, nullptr, registro.data());
        glDeleteShader(s);
        throw runtime_error("Erro ao compilar shader: " + registro);
    }
    return s;
}

GLuint criarPrograma(const char* vs, const char* fs) {
    GLuint v = compilarShader(GL_VERTEX_SHADER, vs);
    GLuint f = compilarShader(GL_FRAGMENT_SHADER, fs);
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = GL_FALSE;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (ok != GL_TRUE) {
        GLint tam = 0;
        glGetProgramiv(p, GL_INFO_LOG_LENGTH, &tam);
        string registro(static_cast<size_t>(tam), '\0');
        glGetProgramInfoLog(p, tam, nullptr, registro.data());
        glDeleteProgram(p);
        throw runtime_error("Erro ao linkar programa: " + registro);
    }
    return p;
}

// ---------------------------------------------------------------------
// Renderizador: sabe desenhar quads (retangulos) e losangos com textura.
// Tudo no jogo (tiles, moedas, personagem, HUD) e desenhado por aqui.
// ---------------------------------------------------------------------
class Renderizador {
public:
    Renderizador() {
        programa = criarPrograma(kVertice, kFragmento);  // compila o shader
        configurarMalhas();  // cria as formas (retangulo e losango)
        guardarUniforms();   // guarda os "enderecos" das variaveis do shader
    }
    ~Renderizador() {
        if (retVbo) glDeleteBuffers(1, &retVbo);
        if (retVao) glDeleteVertexArrays(1, &retVao);
        if (losangoVbo) glDeleteBuffers(1, &losangoVbo);
        if (losangoVao) glDeleteVertexArrays(1, &losangoVao);
        if (programa) glDeleteProgram(programa);
    }

    // Chamada uma vez por quadro, antes de desenhar a cena.
    void iniciar() const {
        glUseProgram(programa);
        glActiveTexture(GL_TEXTURE0);
        glUniform1i(locTextura, 0);
        glUniform2f(locResolucao, float(LARGURA_MUNDO), float(ALTURA_MUNDO));
    }

    // Desenha um quad retangular usando a textura inteira
    void desenharQuad(const Textura& tex, float cx, float cy, float w, float h,
                      float tintaR = 1, float tintaG = 1, float tintaB = 1, float opacidade = 1) const {
        desenhar(retVao, tex, cx, cy, w, h, false, 0.0f, 0.0f, 1.0f, 1.0f, tintaR, tintaG, tintaB, opacidade);
    }

    // Desenha um tile em forma de losango
    void desenharLosango(const Textura& tex, float cx, float cy, float w, float h,
                         float tintaR = 1, float tintaG = 1, float tintaB = 1, float opacidade = 1) const {
        desenhar(losangoVao, tex, cx, cy, w, h, false, 0.0f, 0.0f, 1.0f, 1.0f, tintaR, tintaG, tintaB, opacidade);
    }

    // Desenha um quadro (coluna,linha) de uma spritesheet em grade.
    // Calcula que pedaco da textura usar (coordenadas UV) e desenha so ele.
    void desenharSprite(const Textura& tex, float cx, float cy, float w, float h, bool espelharH,
                        int coluna, int linha, int colunas, int linhas, bool espelharV) const {
        const float su = 1.0f / float(colunas);   // largura de 1 quadro (0..1)
        const float sv = 1.0f / float(linhas);    // altura  de 1 quadro (0..1)
        const float ou = coluna * su;             // deslocamento ate o quadro
        const float ov = espelharV ? (1.0f - (linha + 1) * sv) : (linha * sv);
        desenhar(retVao, tex, cx, cy, w, h, espelharH, ou, ov, su, sv, 1, 1, 1, 1);
    }

private:
    GLuint programa = 0;
    GLuint retVao = 0, retVbo = 0;
    GLuint losangoVao = 0, losangoVbo = 0;
    GLint locResolucao = -1, locCentro = -1, locTamanho = -1, locTextura = -1;
    GLint locEspelharH = -1, locDeslocUv = -1, locEscalaUv = -1, locTinta = -1;

    // Funcao interna: configura as variaveis do shader e manda desenhar.
    // (cx,cy)=centro na tela, (w,h)=tamanho, ou/ov/su/sv=pedaco da textura,
    // tr/tg/tb/ta=cor multiplicada (tinta).
    void desenhar(GLuint vao, const Textura& tex, float cx, float cy, float w, float h, bool espelharH,
                  float ou, float ov, float su, float sv,
                  float tr, float tg, float tb, float ta) const {
        glBindVertexArray(vao);
        glBindTexture(GL_TEXTURE_2D, tex.id);
        glUniform2f(locCentro, cx, cy);
        glUniform2f(locTamanho, w, h);
        glUniform1i(locEspelharH, espelharH ? 1 : 0);
        glUniform2f(locDeslocUv, ou, ov);
        glUniform2f(locEscalaUv, su, sv);
        glUniform4f(locTinta, tr, tg, tb, ta);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }

    GLuint criarMalha(const float* vertices, size_t bytes) {
        GLuint vao, vbo;
        glGenVertexArrays(1, &vao);
        glGenBuffers(1, &vbo);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(bytes), vertices, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
        ultimoVbo = vbo;
        return vao;
    }

    GLuint ultimoVbo = 0;

    void configurarMalhas() {
        // quad retangular [-0.5,0.5]
        const float ret[] = {
            -0.5f, -0.5f, 0.0f, 0.0f,
             0.5f, -0.5f, 1.0f, 0.0f,
            -0.5f,  0.5f, 0.0f, 1.0f,
            -0.5f,  0.5f, 0.0f, 1.0f,
             0.5f, -0.5f, 1.0f, 0.0f,
             0.5f,  0.5f, 1.0f, 1.0f,
        };
        retVao = criarMalha(ret, sizeof(ret));
        retVbo = ultimoVbo;

        // losango: as 4 pontas recebem os 4 cantos da textura
        const float losango[] = {
            0.0f, -0.5f, 0.0f, 0.0f,   // topo
            0.5f,  0.0f, 1.0f, 0.0f,   // direita
            0.0f,  0.5f, 1.0f, 1.0f,   // baixo
            0.0f, -0.5f, 0.0f, 0.0f,   // topo
            0.0f,  0.5f, 1.0f, 1.0f,   // baixo
           -0.5f,  0.0f, 0.0f, 1.0f,   // esquerda
        };
        losangoVao = criarMalha(losango, sizeof(losango));
        losangoVbo = ultimoVbo;
    }

    void guardarUniforms() {
        locResolucao = glGetUniformLocation(programa, "uResolution");
        locCentro    = glGetUniformLocation(programa, "uCenter");
        locTamanho   = glGetUniformLocation(programa, "uSize");
        locTextura   = glGetUniformLocation(programa, "uTexture");
        locEspelharH = glGetUniformLocation(programa, "uFlipH");
        locDeslocUv  = glGetUniformLocation(programa, "uUvOffset");
        locEscalaUv  = glGetUniformLocation(programa, "uUvScale");
        locTinta     = glGetUniformLocation(programa, "uTint");
    }

    // Vertex shader: coloca cada vertice na tela e passa a coordenada da textura.
    static constexpr const char* kVertice = R"glsl(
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
    static constexpr const char* kFragmento = R"glsl(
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
string localizarRecurso(const string& nome) {
    const char* prefixos[] = {"assets/", "../assets/", "../../assets/", ""};
    for (const char* p : prefixos) {
        string caminho = string(p) + nome;
        ifstream f(caminho.c_str());
        if (f.good()) return caminho;
    }
    return "assets/" + nome;
}

// ---------------------------------------------------------------------
// Estruturas que guardam o que foi lido do arquivo de configuracao.
// ---------------------------------------------------------------------

// Um tipo de tile: se da pra andar nele e qual imagem usar.
struct TipoTile {
    bool   caminhavel = true;
    string arquivoTextura;   // imagem do tile (losango)
};

// Uma moeda no mapa (posicao e se ja foi coletada).
struct Moeda {
    int linha, coluna;
    bool coletada = false;
};

// Tudo o que o arquivo map.txt define.
struct ConfigJogo {
    int largura = 0;                        // largura do mapa (em tiles)
    int altura = 0;                         // altura  do mapa (em tiles)
    vector<TipoTile> tiposTile;             // tipos de tile (TILESET)
    unordered_map<char, int> simboloParaId; // simbolo do mapa -> indice do tipo
    vector<int> layout;                     // o desenho do mapa (LAYOUT)

    int linhaInicio = 0, colunaInicio = 0;  // onde o jogador comeca
    bool temObjetivo = false;
    int linhaObjetivo = 0, colunaObjetivo = 0; // tile do objetivo (bandeira)
    vector<Moeda> moedas;                   // moedas a coletar
    vector<pair<int, int>> lava;            // tiles de lava (perigo)

    // imagens dos objetos
    string arquivoObjetivo = "tiles/Top-Down Simple Summer_Prop - Flag.png"; // objetivo
    string arquivoLava = "tiles/red.png";                                     // lava

    // configuracao do personagem (SPRITE)
    string arquivoSprite = "character.png";
    int spriteColunas = 4, spriteLinhas = 4; // grade da spritesheet
    int spriteNumQuadros = 0;                // >0: sequencia de arquivos
    float desenhoLargura = 48.0f, desenhoAltura = 64.0f; // tamanho na tela
    bool espelharV = false;
};

// Remove espacos em branco do inicio e do fim de um texto.
static string aparar(const string& s) {
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == string::npos) return "";
    const auto b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Le o arquivo map.txt linha por linha. O arquivo e dividido em secoes
// (TILESET, LAYOUT, OBJECTS, SPRITE, ASSETS); guardamos em qual secao
// estamos e interpretamos cada linha de acordo.
ConfigJogo lerConfig(const string& caminho) {
    ifstream arquivo(caminho);
    if (!arquivo.good())
        throw runtime_error("Nao foi possivel abrir o mapa: " + caminho);

    ConfigJogo cfg;
    enum Secao { NENHUMA, TILESET, LAYOUT, OBJECTS, SPRITE, ASSETS } secao = NENHUMA;
    vector<string> linhasLayout;  // linhas do desenho do mapa

    string bruta;
    while (getline(arquivo, bruta)) {
        // remove comentário: '#' no início da linha ou precedido por espaço
        for (size_t i = 0; i < bruta.size(); ++i) {
            if (bruta[i] == '#' && (i == 0 || bruta[i - 1] == ' ' || bruta[i - 1] == '\t')) {
                bruta = bruta.substr(0, i);
                break;
            }
        }
        const string linha = aparar(bruta);
        if (linha.empty()) continue;

        if (secao == LAYOUT && linha != "END") {
            linhasLayout.push_back(linha);
            continue;
        }

        istringstream ss(linha);
        string tok;
        ss >> tok;   // primeira palavra da linha (comando ou nome de secao)

        if (tok == "WIDTH")        { ss >> cfg.largura; }
        else if (tok == "HEIGHT")  { ss >> cfg.altura; }
        else if (tok == "TILESET") { secao = TILESET; }
        else if (tok == "LAYOUT")  { secao = LAYOUT; }
        else if (tok == "OBJECTS") { secao = OBJECTS; }
        else if (tok == "SPRITE")  { secao = SPRITE; }
        else if (tok == "ASSETS")  { secao = ASSETS; }
        else if (tok == "END")     { secao = NENHUMA; }
        else if (secao == ASSETS) {
            // resto da linha = nome do arquivo
            string resto;
            getline(ss, resto);
            resto = aparar(resto);
            if (tok == "GOAL")      cfg.arquivoObjetivo = resto;
            else if (tok == "LAVA") cfg.arquivoLava = resto;
        }
        else if (secao == TILESET) {
            TipoTile t;
            int podeAndar = 1;
            ss >> podeAndar >> t.arquivoTextura;
            t.caminhavel = (podeAndar != 0);
            const char simbolo = tok[0];
            cfg.simboloParaId[simbolo] = static_cast<int>(cfg.tiposTile.size());
            cfg.tiposTile.push_back(t);
        }
        else if (secao == OBJECTS) {
            int r, c;
            ss >> r >> c;
            if (tok == "START")      { cfg.linhaInicio = r; cfg.colunaInicio = c; }
            else if (tok == "GOAL")  { cfg.temObjetivo = true; cfg.linhaObjetivo = r; cfg.colunaObjetivo = c; }
            else if (tok == "COIN")  { cfg.moedas.push_back({r, c, false}); }
            else if (tok == "LAVA")  { cfg.lava.push_back({r, c}); }
        }
        else if (secao == SPRITE) {
            if (tok == "FILE")        { string resto; getline(ss, resto); cfg.arquivoSprite = aparar(resto); }
            else if (tok == "COLS")   { ss >> cfg.spriteColunas; }
            else if (tok == "ROWS")   { ss >> cfg.spriteLinhas; }
            else if (tok == "FRAMES") { ss >> cfg.spriteNumQuadros; }
            else if (tok == "DRAW_W") { ss >> cfg.desenhoLargura; }
            else if (tok == "DRAW_H") { ss >> cfg.desenhoAltura; }
            else if (tok == "FLIP_V") { int v; ss >> v; cfg.espelharV = (v != 0); }
        }
    }

    // confere se o desenho do mapa bate com WIDTH x HEIGHT e converte
    // cada simbolo (ex.: 'G', 'W') no indice do tipo de tile.
    if (cfg.largura <= 0 || cfg.altura <= 0)
        throw runtime_error("WIDTH/HEIGHT invalidos no mapa.");
    if (static_cast<int>(linhasLayout.size()) != cfg.altura)
        throw runtime_error("LAYOUT tem " + to_string(linhasLayout.size()) +
                            " linhas, esperado " + to_string(cfg.altura) + ".");

    cfg.layout.resize(static_cast<size_t>(cfg.largura * cfg.altura));
    for (int r = 0; r < cfg.altura; ++r) {
        const string& linha = linhasLayout[static_cast<size_t>(r)];
        if (static_cast<int>(linha.size()) != cfg.largura)
            throw runtime_error("Linha " + to_string(r) + " do LAYOUT tem largura " +
                                to_string(linha.size()) + ", esperado " +
                                to_string(cfg.largura) + ".");
        for (int c = 0; c < cfg.largura; ++c) {
            const char simbolo = linha[static_cast<size_t>(c)];
            const auto it = cfg.simboloParaId.find(simbolo);
            if (it == cfg.simboloParaId.end())
                throw runtime_error(string("Simbolo desconhecido no LAYOUT: '") +
                                    simbolo + "' (defina-o no TILESET).");
            cfg.layout[static_cast<size_t>(r * cfg.largura + c)] = it->second;
        }
    }
    return cfg;
}

// Desenha a textura da moeda no codigo (circulo dourado com brilho).
Textura criarTexturaMoeda() {
    Imagem img(24, 24);
    img.preencherCirculo(12, 12, 10, {120, 90, 10, 255});
    img.preencherCirculo(12, 12, 8.5f, {235, 200, 40, 255});
    img.preencherCirculo(12, 12, 5.0f, {255, 235, 120, 255});
    img.retangulo(9, 6, 3, 12, {255, 250, 200, 255});
    return enviarTextura(img);
}

// #####################################################################
// ## PARTE 3 - LOGICA DO JOGO E LOOP PRINCIPAL                        ##
// ## personagem, movimento, colisoes, desenho da cena e main()        ##
// #####################################################################

// Situacao atual da partida.
enum class EstadoJogo { Jogando, Venceu, Morreu };

// Guarda todo o estado do jogo enquanto ele roda.
struct Jogo {
    ConfigJogo config;  // dados lidos do arquivo
    TileMap mapaTiles;  // grade de tiles (classe auxiliar)
    DiamondView visao;  // converte (linha,coluna) <-> posicao na tela

    vector<Moeda> moedas;          // moedas (com o estado "coletada")

    // --- personagem ---
    int coluna = 0, linha = 0;     // tile onde esta
    int colunaAlvo = 0, linhaAlvo = 0; // tile para onde esta andando
    float xAtual = 0, yAtual = 0;  // posicao atual na tela (pixels)
    float deX = 0, deY = 0;        // de onde saiu (para a animacao do passo)
    float paraX = 0, paraY = 0;    // para onde vai
    float progresso = 0.0f;        // progresso do passo (0 a 1)
    bool movendo = false;          // esta andando entre dois tiles?
    bool espelharH = false;        // espelhar o sprite (indo para a esquerda)
    int  direcaoSprite = 0;        // direcao do sprite: 0=baixo 1=esq 2=dir 3=cima
    int  quadro = 0;               // quadro atual da animacao
    float cronometroQuadro = 0.0f; // tempo acumulado para trocar de quadro

    int coletadas = 0;             // moedas coletadas
    int totalMoedas = 0;           // total de moedas
    EstadoJogo estado = EstadoJogo::Jogando;
    float flashMorte = 0.0f;

    float origemX = 0, origemY = 0; // canto do mapa na tela (para centralizar)

    // Monta o jogo a partir da configuracao lida do arquivo.
    Jogo(const ConfigJogo& c)
        : config(c), mapaTiles(c.largura, c.altura, 0) {
        origemX = LARGURA_MUNDO * 0.5f;
        origemY = ALTURA_MUNDO * 0.5f - (c.altura + c.largura - 2) * (TILE_ALTURA * 0.25f);
        for (int r = 0; r < c.altura; ++r)
            for (int cc = 0; cc < c.largura; ++cc)
                mapaTiles.setTile(cc, r, static_cast<unsigned char>(c.layout[r * c.largura + cc]));
        reiniciar();
    }

    // Reinicia a fase (no comeco e ao apertar R).
    void reiniciar() {
        moedas = config.moedas;
        totalMoedas = static_cast<int>(moedas.size());
        coletadas = 0;
        coluna = config.colunaInicio;
        linha = config.linhaInicio;
        colunaAlvo = coluna;
        linhaAlvo = linha;
        movendo = false;
        progresso = 0.0f;
        quadro = 0;
        direcaoSprite = 0;
        estado = EstadoJogo::Jogando;
        flashMorte = 0.0f;
        centroTile(coluna, linha, xAtual, yAtual);
    }

    // Calcula a posicao na tela (em pixels) do centro de um tile.
    void centroTile(int c, int r, float& sx, float& sy) const {
        float tx, ty;
        visao.computeDrawPosition(c, r, TILE_LARGURA, TILE_ALTURA, tx, ty);
        sx = origemX + tx;
        sy = origemY + ty;
    }

    // O tile (c,r) esta dentro do mapa?
    bool dentroLimites(int c, int r) const {
        return c >= 0 && c < config.largura && r >= 0 && r < config.altura;
    }

    // Indice do tipo de tile naquela posicao.
    int tileEm(int c, int r) const {
        return const_cast<TileMap&>(mapaTiles).getTile(c, r);
    }

    // Da pra andar nesse tile? (dentro do mapa e marcado como caminhavel)
    bool caminhavel(int c, int r) const {
        if (!dentroLimites(c, r)) return false;
        const int id = tileEm(c, r);
        return config.tiposTile[static_cast<size_t>(id)].caminhavel;
    }

};

// Le o teclado e devolve a direcao desejada (uma das 8 do DiamondView).
// Teclas opostas/combinadas viram diagonais. Retorna 0 se nada apertado.
int direcaoDesejada() {
    const bool cima     = gTeclado.pressionada(GLFW_KEY_W) || gTeclado.pressionada(GLFW_KEY_UP);
    const bool baixo    = gTeclado.pressionada(GLFW_KEY_S) || gTeclado.pressionada(GLFW_KEY_DOWN);
    const bool esquerda = gTeclado.pressionada(GLFW_KEY_A) || gTeclado.pressionada(GLFW_KEY_LEFT);
    const bool direita  = gTeclado.pressionada(GLFW_KEY_D) || gTeclado.pressionada(GLFW_KEY_RIGHT);

    if (cima && direita)   return DIRECTION_NORTHEAST;
    if (cima && esquerda)  return DIRECTION_NORTHWEST;
    if (baixo && direita)  return DIRECTION_SOUTHEAST;
    if (baixo && esquerda) return DIRECTION_SOUTHWEST;
    if (cima)              return DIRECTION_NORTH;
    if (baixo)             return DIRECTION_SOUTH;
    if (direita)           return DIRECTION_EAST;
    if (esquerda)          return DIRECTION_WEST;
    return 0;
}

// A partir da direcao, escolhe a linha do sprite e se deve espelhar.
void direcaoParaSprite(int dir, int& direcaoSprite, bool& espelharH) {
    // espelha horizontalmente ao ir para a esquerda
    espelharH = (dir == DIRECTION_WEST || dir == DIRECTION_NORTHWEST || dir == DIRECTION_SOUTHWEST);
    switch (dir) {
        case DIRECTION_NORTH:                               direcaoSprite = 3; break;
        case DIRECTION_SOUTH:                               direcaoSprite = 0; break;
        case DIRECTION_EAST:                                direcaoSprite = 2; break;
        case DIRECTION_WEST:                                direcaoSprite = 1; break;
        case DIRECTION_NORTHEAST: case DIRECTION_SOUTHEAST: direcaoSprite = 2; break;
        case DIRECTION_NORTHWEST: case DIRECTION_SOUTHWEST: direcaoSprite = 1; break;
        default: break;
    }
}

// Tenta iniciar um passo: olha a tecla, calcula o tile vizinho e, se for
// caminhavel, comeca a animacao de andar de um centro de tile ao outro.
void tentarIniciarMovimento(Jogo& j) {
    const int dir = direcaoDesejada();
    if (dir == 0) return;                      // nenhuma tecla de movimento

    int c = j.coluna, r = j.linha;
    j.visao.computeTileWalking(c, r, dir);     // descobre o tile vizinho (isometrico)
    direcaoParaSprite(dir, j.direcaoSprite, j.espelharH);
    if (j.direcaoSprite >= j.config.spriteLinhas) j.direcaoSprite = 0;

    if (!j.caminhavel(c, r)) return;           // fora do mapa ou tile bloqueado

    j.colunaAlvo = c;
    j.linhaAlvo = r;
    j.deX = j.xAtual;
    j.deY = j.yAtual;
    j.centroTile(c, r, j.paraX, j.paraY);
    j.progresso = 0.0f;
    j.movendo = true;
}

// Chamada quando o personagem chega ao centro do tile de destino.
// Verifica lava (morte), coleta moeda e checa a vitoria.
void resolverChegada(Jogo& j) {
    j.coluna = j.colunaAlvo;
    j.linha = j.linhaAlvo;

    // pisou na lava? morre
    for (const auto& l : j.config.lava) {
        if (l.first == j.linha && l.second == j.coluna) {
            j.estado = EstadoJogo::Morreu;
            j.flashMorte = 1.0f;
            return;
        }
    }

    // tem moeda aqui? coleta
    for (auto& moeda : j.moedas) {
        if (!moeda.coletada && moeda.linha == j.linha && moeda.coluna == j.coluna) {
            moeda.coletada = true;
            ++j.coletadas;
        }
    }

    // coletou todas? venceu
    if (j.totalMoedas > 0 && j.coletadas >= j.totalMoedas)
        j.estado = EstadoJogo::Venceu;
}

// Atualiza o jogo a cada quadro: avanca o passo e a animacao, ou comeca
// um novo passo se uma tecla estiver pressionada. dt = tempo desde o ultimo quadro.
void atualizarJogo(Jogo& j, float dt) {
    if (j.flashMorte > 0.0f) j.flashMorte = max(0.0f, j.flashMorte - dt * 2.0f);

    if (j.estado != EstadoJogo::Jogando) {
        if (gReiniciarPressionado) { j.reiniciar(); gReiniciarPressionado = false; }
        return;
    }
    gReiniciarPressionado = false;

    if (j.movendo) {
        j.progresso += dt / TEMPO_MOVIMENTO;
        if (j.progresso >= 1.0f) {
            j.progresso = 1.0f;
            j.xAtual = j.paraX;
            j.yAtual = j.paraY;
            j.movendo = false;
            resolverChegada(j);
        } else {
            j.xAtual = j.deX + (j.paraX - j.deX) * j.progresso;
            j.yAtual = j.deY + (j.paraY - j.deY) * j.progresso;
        }
        // animação de caminhada
        const int tamAnim = j.config.spriteNumQuadros > 0 ? j.config.spriteNumQuadros : j.config.spriteColunas;
        j.cronometroQuadro += dt;
        if (j.cronometroQuadro >= TEMPO_QUADRO) {
            j.cronometroQuadro -= TEMPO_QUADRO;
            j.quadro = (j.quadro + 1) % max(1, tamAnim);
        }
    } else if (j.estado == EstadoJogo::Jogando) {
        tentarIniciarMovimento(j);
        if (!j.movendo) {
            j.quadro = 0; j.cronometroQuadro = 0.0f;
        }
    }
}

// ---------------------------------------------------------------------
// Desenho da cena (chamado a cada quadro)
// ---------------------------------------------------------------------

// Desenha um objeto "em pe" (a bandeira) apoiado no centro do tile,
// mantendo a proporcao original da imagem.
static void desenharBillboard(const Renderizador& rend, const Textura& tex, float sx, float sy, float alturaAlvo) {
    const float proporcao = (tex.altura > 0) ? float(tex.largura) / float(tex.altura) : 1.0f;
    const float h = alturaAlvo;
    const float w = h * proporcao;
    rend.desenharQuad(tex, sx, sy - h * 0.5f + TILE_ALTURA * 0.30f, w, h);
}

// Desenha o mapa e tudo que esta nele, na ordem certa (de tras pra frente).
void renderizarJogo(const Renderizador& rend, const Jogo& j,
                    const vector<Textura>& texturasTile,
                    const Textura& texturaMoeda, const Textura& texturaLava, const Textura& texturaObjetivo,
                    const Textura& sprite, const vector<Textura>& quadrosSprite) {
    // 1) tiles, do fundo para a frente (soma linha+coluna define a ordem)
    for (int soma = 0; soma <= j.config.largura + j.config.altura - 2; ++soma) {
        for (int r = 0; r < j.config.altura; ++r) {
            const int c = soma - r;
            if (c < 0 || c >= j.config.largura) continue;
            float sx, sy;
            j.centroTile(c, r, sx, sy);
            const int id = j.tileEm(c, r);
            rend.desenharLosango(texturasTile[static_cast<size_t>(id)], sx, sy, TILE_LARGURA, TILE_ALTURA);
        }
    }

    // 2) lava
    for (const auto& l : j.config.lava) {
        float sx, sy;
        j.centroTile(l.second, l.first, sx, sy);
        rend.desenharLosango(texturaLava, sx, sy, TILE_LARGURA, TILE_ALTURA);
    }

    // 3) objetivo
    if (j.config.temObjetivo) {
        float sx, sy;
        j.centroTile(j.config.colunaObjetivo, j.config.linhaObjetivo, sx, sy);
        desenharBillboard(rend, texturaObjetivo, sx, sy, TILE_ALTURA * 2.2f);
    }

    // 4) moedas
    for (const auto& moeda : j.moedas) {
        if (moeda.coletada) continue;
        float sx, sy;
        j.centroTile(moeda.coluna, moeda.linha, sx, sy);
        rend.desenharQuad(texturaMoeda, sx, sy - 8.0f, 20.0f, 20.0f);
    }

    // 5) personagem
    const float px = j.xAtual;
    const float py = j.yAtual - j.config.desenhoAltura * 0.5f + TILE_ALTURA * 0.25f;
    if (!quadrosSprite.empty()) {
        // sequência de arquivos: cada quadro é uma textura inteira
        const int f = j.quadro % static_cast<int>(quadrosSprite.size());
        rend.desenharSprite(quadrosSprite[static_cast<size_t>(f)], px, py,
                            j.config.desenhoLargura, j.config.desenhoAltura, j.espelharH, 0, 0, 1, 1, j.config.espelharV);
    } else {
        // spritesheet em grade
        rend.desenharSprite(sprite, px, py, j.config.desenhoLargura, j.config.desenhoAltura, j.espelharH,
                            j.quadro, j.direcaoSprite, j.config.spriteColunas, j.config.spriteLinhas, j.config.espelharV);
    }
}

// Desenha a interface (HUD): uma fileira de moedas (as coletadas ficam
// acesas) e o banner de vitoria ou de morte no centro da tela.
void renderizarHud(const Renderizador& rend, const Jogo& j, const Textura& texturaMoeda,
                   const Textura& bannerVitoria, const Textura& bannerMorte) {
    const float inicioX = 20.0f;
    const float y = 24.0f;
    for (int i = 0; i < j.totalMoedas; ++i) {
        const float x = inicioX + i * 22.0f;
        const float tinta = (i < j.coletadas) ? 1.0f : 0.25f;  // acesa ou apagada
        rend.desenharQuad(texturaMoeda, x, y, 18.0f, 18.0f, tinta, tinta, tinta);
    }
    if (j.estado == EstadoJogo::Venceu)
        rend.desenharQuad(bannerVitoria, LARGURA_MUNDO * 0.5f, ALTURA_MUNDO * 0.5f, 360.0f, 90.0f);
    else if (j.estado == EstadoJogo::Morreu)
        rend.desenharQuad(bannerMorte, LARGURA_MUNDO * 0.5f, ALTURA_MUNDO * 0.5f, 360.0f, 90.0f);
}

// Desenha no codigo a textura de um banner (moldura colorida).
Textura criarBanner(Cor c) {
    Imagem img(360, 90, {0, 0, 0, 200});
    img.retangulo(0, 0, 360, 6, c);
    img.retangulo(0, 84, 360, 6, c);
    img.retangulo(0, 0, 6, 90, c);
    img.retangulo(354, 0, 6, 90, c);
    img.retangulo(20, 38, 320, 14, c);  // barra central
    return enviarTextura(img);
}

// ---------------------------------------------------------------------
// Callbacks do GLFW (a janela chama estas funcoes quando algo acontece)
// ---------------------------------------------------------------------

// Chamada quando uma tecla e apertada ou solta.
void callbackTecla(GLFWwindow* janela, int tecla, int, int acao, int) {
    if (tecla == GLFW_KEY_ESCAPE && acao == GLFW_PRESS) {
        glfwSetWindowShouldClose(janela, GLFW_TRUE);  // ESC fecha o jogo
        return;
    }
    if (tecla == GLFW_KEY_R && acao == GLFW_PRESS) gReiniciarPressionado = true;
    if (acao == GLFW_PRESS)   gTeclado.definir(tecla, true);
    if (acao == GLFW_RELEASE) gTeclado.definir(tecla, false);
}

// Chamada quando a janela muda de tamanho: mantem a proporcao da tela.
void callbackTamanhoJanela(GLFWwindow*, int largura, int altura) {
    const float alvo = float(LARGURA_MUNDO) / float(ALTURA_MUNDO);
    int vl = largura;
    int va = static_cast<int>(round(largura / alvo));
    if (va > altura) {
        va = altura;
        vl = static_cast<int>(round(altura * alvo));
    }
    glViewport((largura - vl) / 2, (altura - va) / 2, vl, va);
}

// ---------------------------------------------------------------------
// main: prepara janela/OpenGL, carrega o jogo e roda o loop principal.
// ---------------------------------------------------------------------
int main() {
    try {
        // 1) inicia a biblioteca de janela e pede um contexto OpenGL 3.3
        if (!glfwInit()) throw runtime_error("Falha ao iniciar GLFW.");

        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

        GLFWwindow* janela =
            glfwCreateWindow(LARGURA_MUNDO, ALTURA_MUNDO, "Tilemap Isometrico - Diamond", nullptr, nullptr);
        if (!janela) { glfwTerminate(); throw runtime_error("Falha ao criar janela."); }

        glfwMakeContextCurrent(janela);
        glfwSetKeyCallback(janela, callbackTecla);
        glfwSetFramebufferSizeCallback(janela, callbackTamanhoJanela);
        glfwSwapInterval(1);

        if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
            glfwDestroyWindow(janela);
            glfwTerminate();
            throw runtime_error("Falha ao iniciar GLAD.");
        }

        // liga a transparencia (para os PNGs com fundo transparente)
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        int fbL = 0, fbA = 0;
        glfwGetFramebufferSize(janela, &fbL, &fbA);
        callbackTamanhoJanela(janela, fbL, fbA);

        // 2) le o arquivo de mapa e monta o estado do jogo
        const string caminhoMapa = localizarRecurso("map.txt");
        ConfigJogo config = lerConfig(caminhoMapa);
        cout << "Mapa carregado: " << caminhoMapa << " (" << config.largura << "x" << config.altura
             << ", " << config.moedas.size() << " moedas)\n";

        Renderizador renderizador;
        Jogo jogo(config);

        // texturas de tile (losango) carregadas dos PNGs
        vector<Textura> texturasTile;
        texturasTile.reserve(config.tiposTile.size());
        for (const TipoTile& t : config.tiposTile)
            texturasTile.push_back(carregarTextura(t.arquivoTextura));

        // texturas
        Textura texturaObjetivo = carregarTextura(config.arquivoObjetivo);
        Textura texturaLava = carregarTextura(config.arquivoLava);
        Textura texturaMoeda = criarTexturaMoeda();
        Textura bannerVitoria = criarBanner({90, 230, 120, 255});
        Textura bannerMorte   = criarBanner({230, 80, 80, 255});

        // personagem: ou uma sequencia de imagens (FRAMES) ou uma spritesheet
        Textura sprite;
        vector<Textura> quadrosSprite;
        if (config.spriteNumQuadros > 0) {
            // carrega cada quadro (ex.: ..._000.png, ..._001.png, ...)
            for (int i = 0; i < config.spriteNumQuadros; ++i)
                quadrosSprite.push_back(carregarTextura(nomeQuadro(config.arquivoSprite, i)));
            cout << "Personagem: " << quadrosSprite.size() << " quadros de '"
                 << config.arquivoSprite << "'\n";
        } else {
            sprite = carregarTextura(config.arquivoSprite);
            cout << "Spritesheet: " << localizarRecurso(config.arquivoSprite) << "\n";
        }

        cout << "Controles: WASD/setas = mover (8 direcoes) | R = reiniciar | ESC = sair\n";

        // 3) LOOP PRINCIPAL: repete ate fechar a janela
        double ultimo = glfwGetTime();
        string ultimoTitulo;
        while (!glfwWindowShouldClose(janela)) {
            const double agora = glfwGetTime();
            const float dt = min(float(agora - ultimo), 0.05f); // tempo do quadro
            ultimo = agora;

            glfwPollEvents();         // processa teclado/janela
            atualizarJogo(jogo, dt);  // atualiza a logica do jogo

            // HUD
            string titulo = "Tilemap Isometrico  |  Moedas " +
                            to_string(jogo.coletadas) + "/" +
                            to_string(jogo.totalMoedas);
            if (jogo.estado == EstadoJogo::Venceu) titulo += "  |  VITORIA! (R reinicia)";
            if (jogo.estado == EstadoJogo::Morreu) titulo += "  |  MORREU na lava! (R reinicia)";
            if (titulo != ultimoTitulo) { glfwSetWindowTitle(janela, titulo.c_str()); ultimoTitulo = titulo; }

            // limpa a tela e desenha tudo
            glClearColor(0.07f, 0.09f, 0.12f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);

            renderizador.iniciar();
            renderizarJogo(renderizador, jogo, texturasTile, texturaMoeda, texturaLava, texturaObjetivo, sprite, quadrosSprite);
            renderizarHud(renderizador, jogo, texturaMoeda, bannerVitoria, bannerMorte);

            glfwSwapBuffers(janela);  // mostra o quadro pronto
        }

        glfwDestroyWindow(janela);
        glfwTerminate();
        return 0;
    } catch (const exception& e) {
        cerr << "Erro: " << e.what() << '\n';
        glfwTerminate();
        return 1;
    }
}
