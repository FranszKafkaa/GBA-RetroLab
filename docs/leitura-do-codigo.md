# Por onde começar a ler o RetroLab

O RetroLab é um emulador de GBA e um laboratório de inspeção. Uma sessão mantém
um processador (`Cpu`) e um barramento (`Bus`). O barramento também avança o
relógio dos periféricos. A interface do Studio observa esses componentes, mas
eles não precisam da interface para rodar.

## Organização de diretórios

- [`include/retrolab/`](../include/retrolab/): interfaces públicas do core,
  vídeo, debugger e descoberta.
- [`src/`](../src/): implementações C++ (`.cpp`).
- [`src/internal/`](../src/internal/): headers privados da implementação,
  incluindo os detalhes de renderização, descoberta e painéis SDL3.
- [`tests/`](../tests/): testes originais e replay opcional.

Os headers internos não fazem parte da interface pública do core.

## Siga uma instrução

1. Em [`src/main.cpp`](../src/main.cpp), siga `run_cpu()`: ele carrega o
   cartucho, constrói o barramento e chama `cpu.step()`. Tente
   `./build/cmake/retrolab demo` para ver um exemplo original de ROM pequena.
2. Em [`src/cpu.cpp`](../src/cpu.cpp), `Cpu::step()` atende eventos pendentes,
   busca uma instrução e verifica a condição. O campo T no CPSR escolhe ARM
   (instruções de 32 bits) ou THUMB (16 bits).
3. [`src/instruction.cpp`](../src/instruction.cpp) traduz bits de opcode em uma
   `Instruction`. `decode_arm()` e `decode_thumb()` não executam nada;
   `disassemble()` usa a mesma estrutura para exibir a instrução.
4. De volta à CPU, o interpretador calcula operandos e executa a operação.
   `Cpu::transfer()` reúne as leituras, escritas e trocas simples de memória;
   [`src/modes.cpp`](../src/modes.cpp) reúne transferências múltiplas,
   registradores bancados e exceções. [`src/bios.cpp`](../src/bios.cpp)
   contém as rotinas de BIOS aproximadas usadas quando não há imagem externa.

## Siga a máquina e a tela

| Quando quero entender… | Começo aqui |
| --- | --- |
| Acesso à ROM/RAM, espelhos e EEPROM | [`core.cpp`](../src/core.cpp) |
| Quanto custa um acesso e o que acontece ao passar um ciclo | [`hardware.cpp`](../src/hardware.cpp) (`charge()`, `advance()`) |
| Leitura/escrita dos registradores do hardware | [`io.cpp`](../src/io.cpp) (`read_io()`, `write_io()`) |
| Como um canal DMA copia dados | [`dma.cpp`](../src/dma.cpp) (`run_dma()`) |
| Eventos Direct Sound e FIFOs A/B | [`audio.cpp`](../src/audio.cpp), [`audio.hpp`](../include/retrolab/audio.hpp) |
| Como uma linha vira pixels | [`video.cpp`](../src/video.cpp) (`Video::draw()`) |
| Tiles, sprites, transformações e janela OBJ | [`video_objects.cpp`](../src/video_objects.cpp) |
| A paisagem sintética da demo | [`video_demo.cpp`](../src/video_demo.cpp) |

`Bus::read()` e `Bus::write()` cobram ciclos e podem produzir eventos.
`Bus::peek()` existe para inspeção: não avança o tempo nem consome bits do
EEPROM. O vídeo desenha em um buffer de trás e publica a imagem ao começar o
VBlank. O Studio desenha o quadro publicado, não um quadro pela metade.

## Siga o depurador e a localização do jogador

- [`studio.cpp`](../src/studio.cpp): laço SDL, eventos e avanço da máquina.
  [`studio_keys.hpp`](../src/internal/studio_keys.hpp) concentra **D** (RAM), **H**
  (trace), **E** (instrução) e **K** (PNG). F1–F12 continuam sem atribuição.
- [`panel.cpp`](../src/panel.cpp): coordena a composição do painel, interações,
  comandos e reset de seleção ao trocar de ROM.
  [`panel_ram.cpp`](../src/panel_ram.cpp) renderiza a busca e o personagem;
  [`panel_coverage.cpp`](../src/panel_coverage.cpp) exibe a cobertura e a prévia.
- [`debug.cpp`](../src/debug.cpp): agrega acessos e liga leituras/escritas da
  **mesma** transferência DMA. [`ram_search.cpp`](../src/ram_search.cpp) é
  a busca manual que compara amostras reais da RAM.
- [`discovery.cpp`](../src/discovery.cpp): `discover()` coleta experimentos,
  ordena sprites e endereços, trata sprites compostos e testa as hipóteses.
  Leia essa função primeiro; volte aos auxiliares só quando quiser o detalhe.
  Um teste muda a RAM **da cópia**, nunca da partida. Se mover um eixo também
  deslocar o outro além da tolerância, não conta como coordenada independente.
  Há um limite normal de 24 tentativas e um limite auxiliar de 12 para os
  formatos fracionários alternativos, além de 12 tentativas para endereços
  observados somente nos inputs adicionais (v0.5.3).
- [`discovery_session.cpp`](../src/discovery_session.cpp): agenda testes em
  segundo plano e mantém pistas por ROM. Uma pista antiga não aparece como
  descoberta confirmada sem uma nova verificação. Não há tabela fixa por jogo.

## Verifique antes de mexer

```sh
cmake -S . -B build/cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build/cmake -j4
ctest --test-dir build/cmake --output-on-failure
```

Sem SDL3, use `./scripts/test.sh` para o core e as ferramentas sem janela.
Leia `tests/discovery_tests.cpp` para acompanhar os exemplos independentes,
acoplados e com frações Q5/Q7. O replay opcional em `tests/discovery_game.cpp`
usa apenas a ROM local indicada pelo usuário. Ele não é uma prova de cobertura
de todos os jogos; outros métodos de desenho e estruturas de memória continuam
tendo as limitações descritas no [guia do depurador](debug-v0.5.md).

O código C++ usa quatro espaços e a configuração em `.clang-format`. Rodar o
formatador é opcional: compilar não instala ferramentas adicionais.


## Ferramentas 0.6–0.8

- `audio_explorer.hpp/.cpp`: captura local, metadados FIFO e WAV; `panel_audio.cpp` e `studio_audio.cpp` cuidam da interface e da saída.
- `provenance.hpp/.cpp`: cadeia de transferências por byte; `Coverage` recebe os eventos explícitos; `panel_resource.cpp` liga a origem observada à imagem.
- `state_hash.cpp`: hash canônico dos campos determinísticos da CPU, barramento, PPU e PSG.
- `timeline.hpp/.cpp`: histórico limitado, checkpoints desconectados do host, reprodução de inputs e inspeção de escritas; `panel_time.cpp` é a interface de navegação.


## RetroMod 0.9.1

- `mod_patch.cpp`: codecs IPS/BPS independentes do emulador; verificações de formato, limites e CRC.
- `mod_session.cpp`: imagem original imutável, alterações, histórico limitado e exportação.
- `mod_graphics.cpp`: codificação/decodificação de tiles 4bpp/8bpp e paletas RGB555 em offsets conhecidos.
- `mod_cli.cpp`: comandos headless, saída exclusiva e preview em memória.


### RetroMod visual (0.9.2)

- `mod_resource.cpp`: prova literal, por byte, das origens ROM; recusa cópias truncadas, transformadas e posteriores à renderização.
- `panel_mod.cpp`: editor de tiles/paleta isolado e importação via `ModSession`.
- `studio.cpp`: `Shift+M`, exportação exclusiva BPS e preview em máquina independente com retorno à partida original.
- `mod_resource_tests.cpp` e smoke do Studio: prova de origem, undo/redo, exportação e restauração determinística.
