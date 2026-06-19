# Jogo com Tilemap Isométrico (Diamond) - OpenGL C++

Protótipo de jogo 2D isométrico em C++ com OpenGL, GLFW e GLEW. O mapa, os
tiles caminháveis e o posicionamento dos objetos são lidos de um **arquivo de
configuração** (`assets/map.txt`). O personagem é um **sprite animado** (carregado
de uma spritesheet PNG via `stb_image`, com um sprite procedural de reserva).

## Objetivo do jogo

Colete **todas as moedas** do mapa para vencer, evitando pisar na **lava** (que
reinicia a fase). Tiles bloqueados (água, rocha) não podem ser atravessados.

## Controles

- **WASD** ou **setas**: mover o personagem nas 8 direções isométricas
  (N, S, L, O e diagonais NE, NO, SE, SO). Pressione duas teclas ao mesmo tempo
  (ex.: ↑ + →) para andar nas diagonais.
- **R**: reiniciar a fase (após vencer ou morrer).
- **ESC**: sair.

O movimento é feito **de centro a centro** dos tiles, só permitindo passar para
tiles caminháveis. O contador de moedas aparece como pinos no canto e também no
título da janela.

## Como o mapa é configurado (`assets/map.txt`)

O arquivo tem seções (linhas iniciadas por `#` são comentários):

- `WIDTH` / `HEIGHT`: dimensões do mapa (mínimo 15x15).
- `TILESET`: define cada símbolo de tile — `<simbolo> <caminhavel 0/1> <arquivo> [r g b]`.
  A textura do losango vem de um PNG em `assets/` (ex.: `tiles/green.png`); a coluna
  **caminhavel** é a lógica de tiles caminháveis/bloqueados. O `r g b` opcional é uma cor
  de reserva caso o arquivo não exista.
- `ASSETS`: texturas auxiliares — `GOAL` (prop em pé no tile objetivo) e `LAVA` (losango de
  lava desenhado no chão). O resto da linha é o nome do arquivo (pode ter espaços).
- `LAYOUT`: `HEIGHT` linhas com `WIDTH` símbolos cada, desenhando o mapa.
- `OBJECTS`: posicionamento dos objetos — `START`, `GOAL` (opcional), `COIN`, `LAVA`,
  cada um com `<row> <col>`.
- `SPRITE`: configuração da spritesheet (`FILE`, `COLS`, `ROWS`, `DRAW_W`, `DRAW_H`,
  `FLIP_V`).

Os tiles do mapa usam as texturas isométricas em `assets/tiles/` (`green/brown/blue/purple.png`),
a lava no chão usa `red.png` e o objetivo é o prop **Flag**.

Edite `assets/map.txt` (mover moedas/lava, trocar tiles, redimensionar o mapa) e o
jogo reflete as mudanças na próxima execução.

## Spritesheet do personagem

O personagem é definido na seção `SPRITE` do `map.txt`. Por padrão usa a imagem
`tiles/Wraith_01_Moving Forward_000.png` como um sprite de **um único quadro**
(`COLS 1`, `ROWS 1`) — ao andar para a esquerda ele é espelhado horizontalmente.

Para usar uma spritesheet animada, aponte `FILE` para a imagem e informe `COLS`
(quadros de animação) por `ROWS` linhas (direções, na ordem `0=baixo, 1=esquerda,
2=direita, 3=cima`), ajustando `DRAW_W`/`DRAW_H`. Se a imagem estiver de cabeça para
baixo, use `FLIP_V 1`. **Se o arquivo não existir, um sprite procedural é gerado** para
o jogo continuar rodando.

## Como compilar

Dependências: um compilador C++17, OpenGL, GLFW3 e GLEW.

### Com CMake

```bash
cmake -S . -B build
cmake --build build
```

O executável é gerado em `build/` e a pasta `assets/` é copiada automaticamente para
junto dele.

### Compilação direta (alternativa, MinGW/MSYS2)

Em caminhos com acentos (ex.: `Área de Trabalho`), o GCC do MinGW pode falhar ao
receber o caminho absoluto via CMake. Nesse caso, compile diretamente a partir da
raiz do projeto usando **caminhos relativos**:

```powershell
g++ -std=c++17 -Isrc -O2 src/game_iso.cpp src/stb_image.cpp `
    -o build/game_iso.exe -lglew32 -lglfw3 -lopengl32 -lgdi32
```

Execute a partir da raiz do projeto (para encontrar `assets/`):

```powershell
./build/game_iso.exe
```

## Estrutura

```text
opengl_gameboy_revisado/
├── CMakeLists.txt
├── README.md
├── assets/
│   ├── map.txt            # configuração do mapa/objetos/sprite
│   └── character.png      # (opcional) spritesheet do personagem
└── src/
    ├── game_iso.cpp       # jogo isométrico (alvo principal)
    ├── TileMap.h          # armazenamento do grid de tiles
    ├── DiamondView.h      # projeção diamond + caminhada nas 8 direções
    ├── TilemapView.h      # interface base + constantes de direção
    ├── stb_image.h/.cpp   # carregamento de imagens
    └── main.cpp           # jogo de parallax anterior (não compilado)
```

Os tiles do mapa e os props (objetivo/perigo) são carregados de PNGs em `assets/`; as
moedas, o HUD e o personagem (quando não há spritesheet) são gerados por código, todos com
reserva procedural caso algum arquivo falte.
