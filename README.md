# RetroLab — GBA Reverse Engineering Workbench

**0.5.2-alpha — laboratório ARM7TDMI com descoberta automática de posições, debugger e explorador de recursos.**

O produto final é uma ferramenta de engenharia reversa para GBA, não apenas um player. A arquitetura mantém o core independente das ferramentas e da interface gráfica.

Quer entender o projeto antes de mudar o código? Veja o [guia de leitura por módulo](docs/leitura-do-codigo.md).

## Compilar e executar

O núcleo requer C++23 e CMake 3.20+ ou o script de compilação direta. O visualizador e o exportador PNG usam SDL3 3.4+. Não há ROMs comerciais ou BIOS incluídas.

```sh
cmake -S . -B build/cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build/cmake -j4
ctest --test-dir build/cmake --output-on-failure
./build/cmake/retrolab_studio
./build/cmake/retrolab_studio --png --demo sunset.png
./build/cmake/retrolab demo
./build/cmake/retrolab inspect /path/to/your.gba
./build/cmake/retrolab run /path/to/your.gba --steps 10
./build/cmake/retrolab run /path/to/your.gba --steps 100 --vectors /path/to/vectors.bin
```

Sem SDL3, o CMake cria apenas os alvos sem janela. Para escolher essa configuração explicitamente use `-DRETROLAB_STUDIO=OFF`.

Linux/macOS, alternativa direta sem janela e sem CMake:

```sh
./scripts/test.sh
SANITIZE=1 ./scripts/test.sh
# Para selecionar outro compilador:
CXX=clang++ ./scripts/test.sh
```

Em geradores multi-configuração, use `--config Debug`, `ctest -C Debug` e o executável no subdiretório Debug.

Os atalhos padrão do Studio não usam F1–F12, para facilitar o uso no macOS.

## Widescreen nativo — 0.5.1

Pressione **W** para alternar entre 3:2, 16:10 e 16:9, inclusive em pausa. **I** continua abrindo o debugger. **K** salva a imagem na largura selecionada.

```sh
./build/cmake/retrolab_studio --aspect 16:9 programa.gba
./build/cmake/retrolab_studio --aspect 16:10 --png programa.gba quadro.png 180
```

A PPU mantém os 240 × 160 pixels originais e desenha as laterais a partir da memória de vídeo. Veja [proporções, compatibilidade e testes](docs/widescreen.md).

## Versão 0.5

No Studio, pressione **I** para pausar e abrir o debugger. Clique em uma célula do mapa para inspecionar os acessos à ROM, os bytes e a prévia gráfica. Na demo, a terceira célula da primeira linha mostra a cópia DMA3 da paisagem. **E** avança uma instrução e um clique na desmontagem define o breakpoint.

## Descoberta automática do jogador — 0.5.2

Jogue normalmente e pressione **D** para ver os candidatos a X e Y, valores atuais e instruções que acessam a RAM. O Studio compara comandos e deslocamentos em cópias isoladas da partida. **Q** alterna entre objetos encontrados. **Tab** abre a busca manual. O detector usa o mesmo método em todas as ROMs. A identificação depende da forma como o jogo representa o personagem. Consulte o [guia de evidências e teste sem perfil](docs/debug-v0.5.md#player-ram).

Use **M** para alternar entre a galeria de sprites da VRAM e a prévia da ROM. Clique para ampliar e use **vírgula** ou **ponto** para navegar.

Veja o [guia do debugger e das evidências](docs/debug-v0.5.md).

## Versão 0.4

Abra a demo com `./build/cmake/retrolab_studio`. Use **O** para abrir uma ROM ou arraste o arquivo para a janela. **Espaço** pausa, **N** avança um quadro, **−/+** ajusta a velocidade e **K** salva um PNG no diretório de trabalho.

A PPU produz quadros de 240 × 160 nos modos 0 a 5. Inclui mapas de tiles, scroll, transformações afins, sprites, janelas, mosaico e efeitos de cor. Veja os [controles, testes e limites da versão](docs/video-v0.4.md).

## CPU e periféricos da 0.3

- ARM7TDMI com ALU, shifts, multiplicação curta e longa, SWP, transferências simples e múltiplas, branches, MRS/MSR e SWI.
- THUMB com registradores altos, BL, BX, endereçamento por registrador, cargas com extensão de sinal, PUSH/POP e LDMIA/STMIA.
- Modos de CPU, bancos de registradores, CPSR/SPSR e vetores de exceção.
- Relógio compartilhado, WAITCNT com prefetch, espelhos de RAM, proteção dos vetores, quatro timers, IRQ, DISPSTAT e VCOUNT.
- Quatro canais DMA com prioridade, HBlank/VBlank, filas Direct Sound, captura por linha e requisições externas do cartucho.
- Trace de acessos com ciclo e canal DMA. A inspeção com `peek` preserva o relógio e não gera eventos.
- Inspeção de cabeçalho, demo sintética e programas originais de teste.

O comando `run` inicia em ARM System no endereço 0x08000000. A opção `--vectors` mapeia uma imagem local de até 16 KiB no endereço zero para executar rotinas de exceção. Sem imagem, o núcleo implementa CpuSet, CpuFastSet, Div, DivArm, BgAffineSet, ObjAffineSet, a limpeza do link de RegisterRamReset (máscara 0x20) e o encaminhamento de IRQ para o cartucho. Essas rotinas são aproximações de alto nível. A imagem fornecida tem prioridade. Serviços ausentes ainda podem parar no vetor 0x08. O projeto não inclui BIOS.

Em cartuchos com a assinatura EEPROM_V, as operações DMA3 de EEPROM de 512 bytes e 8 KiB usam memória temporária. Reiniciar, trocar de ROM ou fechar o Studio descarta o progresso. Os registradores de som e link armazenam valores para a inicialização, sem saída sonora ou comunicação entre consoles.

O tempo é aproximado. Ainda faltam boot real, reprodução de áudio, saves persistentes, recompilação e netplay. Veja os [limites e testes da 0.3](docs/hardware-v0.3.md), o [roadmap](docs/roadmap.md) e as [notas da 0.2](docs/cpu-v0.2.md).
