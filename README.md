# Integrantes grupo: Guilherme Rosa, Fabier Brumimg da Silva, Mateus de Moule.

# Trabalho final GB

## Controles

- Setas ou WASD: mover o personagem
- ESC: fechar o jogo
- R: reiniciar

## Como compilar no Ubuntu/Linux

Instale as dependências:

```bash
sudo apt update
sudo apt install build-essential cmake pkg-config libgl1-mesa-dev libglfw3-dev libglew-dev
```

Compile:

```bash
mkdir build
cd build
cmake ..
cmake --build .
```

Execute:

```bash
./game_iso.exe
```