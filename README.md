<div align="center">

# RetroLab

### GBA Reverse Engineering Workbench

**Explore o Game Boy Advance por dentro. Um emulador escrito do zero para quem quer entender jogos, não apenas executá-los.**

`C++23` · `SDL3` · `ARM7TDMI` · `v0.9.2-alpha`

[O que é](#o-que-é-o-retrolab) · [Recursos](#recursos) · [Começar](#começar) · [Arquitetura](#arquitetura) · [Roadmap](#roadmap)

<img src="docs/images/retrolab-studio.png" alt="Tela real do RetroLab Studio: demo Sunset, registradores ARM, disassembly, mapa da ROM, transferência DMA e inspeção de pixels" width="100%">

*RetroLab Studio em execução, com a demo original Sunset. A seleção no mapa de ROM identifica uma transferência DMA3 da paisagem para a VRAM e permite visualizar os dados no explorador.*

</div>

## O que é o RetroLab?

O RetroLab é um **laboratório interativo de engenharia reversa de Game Boy Advance (GBA)**. O objetivo é oferecer um ambiente em que seja possível executar programas, observar o comportamento do hardware emulado e investigar a relação entre código, memória e os recursos que aparecem na tela.

O projeto parte de um núcleo próprio, escrito em C++23, sem incorporar outro core de emulação. A partir dele, o Studio oferece ferramentas de depuração, inspeção de recursos gráficos e descoberta de variáveis na RAM. A ideia é tornar a investigação de jogos um processo experimental, fundamentado em evidências do que o emulador realmente executou.

**Por que criar um emulador para engenharia reversa?**

Imagine poder pausar um jogo, seguir as instruções ARM/THUMB que ele executa, encontrar onde suas coordenadas estão armazenadas, descobrir quem escreveu naquele endereço e observar quais bytes do cartucho foram usados para desenhar uma imagem. Com a mesma máquina emulada servindo de base para todas essas ferramentas, o RetroLab pode relacionar informações que normalmente seriam analisadas separadamente.

## Recursos

| Recurso | O que permite fazer | Estado |
| --- | --- | --- |
| **Emulador GBA** | Executar instruções ARM/THUMB, gerenciar memória, vídeo, timers, DMA e interrupções. | Alpha |
| **RetroTrace / debugger** | Pausar, avançar uma instrução ou quadro, ver registradores, disassembly, breakpoint e acessos observados. | Disponível |
| **Resource Explorer** | Inspecionar o mapa de cobertura de ROM, bytes, transferências DMA e prévias gráficas. | Disponível, parcial |
| **Automatic Player Discovery** | Detectar candidatos a coordenadas X/Y e rastrear os PCs que leem e escrevem na RAM. | Experimental |
| **Direct Sound / FIFO** | Eventos PCM de 8 bits, ciclos, timers, nível da FIFO e requisições DMA. | Experimental |
| **RetroMod** | Editor visual de recursos brutos verificados, tiles 4/8 bpp, RGB555, patches IPS/BPS, undo/redo e preview jogável isolado. | Alpha (0.9.2) |
| **Time Travel** | Shift+B: histórico de até 601 frames, checkpoints, replay com hash de estado, rewind/forward, ramificação e inspeção de escritas. | Alpha (0.8) |
| **Resource Lab** | Shift+R: clique em um pixel e navegue por dados, mapa/OAM, paleta e cadeias de DMA, LZ77 e cópias verificadas até a ROM. | Alpha (0.7) |
| **Audio Explorer** | Shift+A abre captura estéreo de até 4 segundos, waveform, eventos FIFO e status PSG, reprodução/loop e exportação WAV local. | Experimental (0.6.14) |
| **Áudio Direct Sound + PSG** | Seis canais, mixer estéreo com DAC/PWM variável, filtros de saída, reprodução SDL3 a 1x e mute com Y. | Experimental (0.6.14) |
| **Busca manual de RAM** | Comparar amostras, filtrar valores e acompanhar endereços. | Disponível |
| **Sprite e tile viewer** | Explorar sprites OAM, ampliar recursos e interpretar bytes com paletas e formatos gráficos. | Disponível |
| **Widescreen nativo** | Alternar entre 3:2, 16:10 e 16:9 usando dados de vídeo emulados, sem esticar a imagem central. | Experimental |
| **Captura PNG** | Exportar o quadro da PPU na proporção selecionada. | Disponível |

### Debugger e cobertura de ROM

O painel do Studio permite acompanhar registradores da CPU, o CPSR, o endereço da próxima instrução e o código desmontado. Um breakpoint pode interromper a execução no endereço selecionado; um único comando avança uma instrução por vez.

O mapa de cobertura distingue bytes buscados como instruções, lidos pela CPU, transferidos por DMA e ainda não observados. Ao selecionar um bloco, o explorador mostra associações de acesso, bytes e prévias de recursos quando o formato gráfico é conhecido ou informado.

O mapa é construído a partir da execução: regiões nunca observadas permanecem **desconhecidas**. Observar uma leitura, por si só, não prova que um recurso veio daquele endereço. O rastreamento de proveniência completo ainda está no roadmap.

### Descoberta automática do jogador

Como localizar a posição de um personagem sem conhecer previamente o layout de memória do jogo?

O detector acompanha o comportamento da CPU, os objetos gráficos e os controles. Durante a análise, executa pequenos experimentos em cópias isoladas do estado emulado, sem alterar a partida real:

1. Coleta candidatos em EWRAM e IWRAM associados a leituras e escritas.
2. Compara o movimento dos objetos em experimentos com direções e botões diferentes.
3. Classifica valores candidatos, considerando coordenadas inteiras e de ponto fixo.
4. Altera valores em cópias da máquina e verifica se o deslocamento previsto acontece no eixo correspondente, sem movimentar indevidamente o outro eixo.
5. Exibe a evidência disponível, o endereço encontrado e as instruções de leitura e escrita.

A pontuação `2/2` significa que os dois experimentos de deslocamento foram confirmados; `1/2` indica confirmação parcial. Outras inferências, como velocidade, direção, estado, vida e câmera, são apresentadas como hipóteses quando existe evidência insuficiente.

O mecanismo não depende de uma tabela fixa de endereços por ROM. Mesmo assim, não existe garantia de descoberta universal: jogos podem usar representações diferentes, sprites temporários, planos de fundo, coordenadas acopladas ou código ainda não emulado. A busca manual continua disponível.

[Saiba como interpretar as evidências e usar o Player RAM](docs/debug-v0.5.md#player-ram).

### Um core próprio, observável por design

- **CPU:** ARM7TDMI com execução condicional, ALU, shifts, multiplicações, cargas e stores, branches, transferências múltiplas, modos e exceções.
- **Barramento:** mapeamento de ROM/RAM, registradores de hardware, espelhos de memória, acesso com tempo emulado e inspeção sem efeitos colaterais.
- **Hardware:** quatro timers, quatro canais DMA, interrupções, estados de vídeo e funções aproximadas de BIOS.
- **PPU:** modos 0–5, tiles, sprites, paletas, scroll, transformações afins, janelas, mosaico e efeitos de cor.
- **Trace:** eventos com PC, endereço, largura, valor, ciclo e identificação do canal DMA, quando aplicável.

### RetroMod: criar patches sem mexer na ROM original

A primeira versão do RetroMod disponibiliza operações headless sobre uma ROM local. A 0.9.2 acrescenta `Shift+M` no Studio: selecione um pixel, edite o tile ou a cor cuja origem ROM foi verificada, importe um tile bruto/patch com `L`, exporte BPS com `V` e teste em uma máquina isolada com `P`. `Shift+M` retorna à partida original.
Use offsets conhecidos do Resource Lab e exporte apenas o patch (BPS é preferível,
pois valida os CRCs). Exemplo com offset **fictício** de um arquivo de teste:

```sh
./build/cmake/retrolab mod edit base.gba meu-mod.bps 0x100 1234
./build/cmake/retrolab mod apply base.gba meu-mod.bps nova-copia.gba
```

A ROM original nunca é sobrescrita. A edição de sprites completos, animações e
gráficos comprimidos ainda está em desenvolvimento.

[Guia do RetroMod](docs/retromod-v0.9.md)

### RetroTrace: navegação temporal

O Studio mantém um histórico de aproximadamente 10 segundos de execução.
**Shift+B** abre o Time Travel Debugger. Clique na linha do tempo ou use
**[ / ]** para voltar/avançar um frame, **, / .** para saltar 30,
**Home / End** para ir aos extremos. O estado é reconstruído a partir
de checkpoints e verificado por hashes de CPU e hardware a cada frame.
Espaço ou **N** a partir do passado cria um novo ramo, sem alterar a ROM
ou arquivos de save. **G** define um endereço, **V** alterna a largura e
**M** reexecuta o frame anterior, mostrando valor antes/depois, PC e DMA
da última mudança observada.

[Guia do Time Travel](docs/timeline-v0.8.md)

### Text Lab: texto e memória de vídeo

Pressione **T** e clique numa palavra. O modo padrão **Original String**
busca os bytes ASCII/UTF-16LE em RAM e ROM. Digite uma substituição do
mesmo comprimento: o RetroLab testa uma cópia da execução dos últimos
três segundos, antes de o jogo ler o texto. Só permite aplicar se a
substituição for confirmada pelo reconhecimento visual na área selecionada.
**U** restaura o estado anterior enquanto pausado. Nenhum arquivo de ROM
é alterado. **G** mostra os candidatos, endereço e rotina leitora.
Para editar apenas os gráficos, **B** abre o editor visual de palavra
e **C** alterna para células manuais. Strings comprimidas ou não
recuperáveis ainda podem ficar sem confirmação. A busca exige limites de palavra e prioriza os vizinhos reconhecidos; palavras muito curtas sem contexto são filtradas. Quando toda a linha corresponde a um gráfico LZ77 observado, o painel informa a origem raster, sem permitir edição como string.

[Guia do Text Lab](docs/text-lab-v0.6.7.md)

## Começar

### Requisitos

- Compilador com suporte a **C++23**.
- **CMake 3.20+**.
- **SDL3 3.4+** para a interface gráfica e exportação de PNG.

No macOS, caso ainda não tenha as dependências:

```sh
brew install cmake sdl3
```

### Compilar e executar

```sh
git clone https://github.com/FranszKafkaa/RetroLab.git
cd RetroLab

cmake -S . -B build/cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build/cmake -j4
ctest --test-dir build/cmake --output-on-failure

./build/cmake/retrolab_studio
```

O último comando abre a demo Sunset; não é necessário fornecer uma ROM para experimentar o Studio. A Sunset é silenciosa. Para verificar a saída de som com um bip original de diagnóstico, use:

```sh
./build/cmake/retrolab_studio --audio-test
```

Abra sua ROM normalmente para ouvir o áudio Direct Sound e PSG emulado. O Studio reproduz áudio em velocidade 1x e limpa a fila ao pausar, trocar de ROM ou entrar no debugger. Pressione **F** para comparar `filter` (filtro de reconstrução, padrão), `raw` (PCM bruto) e `clean` (anti-imagens adaptativo experimental).

Para executar uma ROM fornecida por você ou exportar uma imagem:

```sh
./build/cmake/retrolab_studio caminho/para/programa.gba
./build/cmake/retrolab_studio --aspect 16:9 caminho/para/programa.gba
./build/cmake/retrolab_studio --png --demo sunset.png
```

Também é possível abrir um arquivo com **O** ou arrastá-lo para a janela.

### Controles

| Tecla | Ação |
| --- | --- |
| **I** | Abrir ou fechar o debugger |
| **T** | Abrir Text Lab: inspecionar e editar gráficos de texto |
| **Shift+A** | Audio Explorer: captura, waveform, reprodução e WAV |
| **Shift+R** | Resource Lab: pixel, mapa, paleta e origem |
| **Shift+B** | Time Travel Debugger: rewind e replay verificado |
| **Shift+T** | Alternar interpretação ARM/THUMB no debugger |
| **D** | Abrir Player RAM e alternar o inspetor de posições/cobertura |
| **E** | Avançar uma instrução |
| **N** | Avançar um quadro |
| **Espaço** | Pausar/continuar |
| **H** | Suspender ou retomar o trace |
| **O** | Abrir ROM |
| **W** | Alternar 3:2, 16:10 e 16:9 |
| **K** | Capturar PNG |
| **Y** | Ligar/desligar o áudio Direct Sound |
| **Q** | Alternar entre objetos detectados |
| **Tab** | Alternar descoberta automática e busca manual de RAM |
| **M** | Alternar galeria de sprites e prévia de ROM |
| **Setas / Z, X / A, S** | Direcional / A, B / L, R do GBA |
| **Enter / Backspace** | Start / Select |

Os atalhos padrão não dependem de F1–F12, facilitando o uso no Mac. Para os comandos avançados, veja o [guia do debugger](docs/debug-v0.5.md) e os [controles do Studio](docs/video-v0.4.md).

### Linha de comando (sem interface)

```sh
./build/cmake/retrolab demo
./build/cmake/retrolab inspect caminho/para/programa.gba
./build/cmake/retrolab run caminho/para/programa.gba --steps 100
./build/cmake/retrolab run caminho/para/programa.gba --steps 100 --vectors caminho/para/vetores.bin
```

Para compilar somente os componentes sem janela, use `-DRETROLAB_STUDIO=OFF`. No Linux/macOS, também há uma alternativa de compilação direta:

```sh
./scripts/test.sh
SANITIZE=1 ./scripts/test.sh
CXX=clang++ ./scripts/test.sh
```

Em geradores multi-configuração, acrescente `--config Debug` à compilação e `-C Debug` ao CTest e use o executável no subdiretório Debug.

## Arquitetura

```mermaid
flowchart TD
    Studio["RetroLab Studio · SDL3"] --> Debug["Debugger · Resource Explorer"]
    CLI["CLI / testes headless"] --> CPU["ARM7TDMI"]
    Debug --> Trace["Trace · cobertura · descoberta"]
    CPU --> Bus["Memory Bus · MMIO"]
    Bus --> Hardware["Timers · DMA · IRQ"]
    Bus --> Video["PPU · sprites · tiles"]
    Bus --> Trace
    Trace -. cópias isoladas .-> Discovery["Experimentos de Player RAM"]
    Discovery --> Debug
```

O core não depende da interface, do futuro recompilador ou do netplay. A interface usa eventos do barramento e consultas de inspeção para apresentar o estado da máquina.

Os headers públicos ficam em [`include/retrolab/`](include/retrolab/); os headers privados em [`src/internal/`](src/internal/), separados das implementações `.cpp` em `src/`.

| Área | Arquivos de entrada |
| --- | --- |
| Decodificação e interpretador ARM/THUMB | [instruction.cpp](src/instruction.cpp), [cpu.cpp](src/cpu.cpp) |
| Memória e periféricos | [core.cpp](src/core.cpp), [hardware.cpp](src/hardware.cpp), [io.cpp](src/io.cpp), [dma.cpp](src/dma.cpp) |
| Renderização do GBA | [video.cpp](src/video.cpp), [video_objects.cpp](src/video_objects.cpp) |
| Debugger e inspeção | [debug.cpp](src/debug.cpp), [ram_search.cpp](src/ram_search.cpp) |
| Descoberta automática | [discovery.cpp](src/discovery.cpp), [discovery_session.cpp](src/discovery_session.cpp) |
| Studio | [studio.cpp](src/studio.cpp), [panel.cpp](src/panel.cpp), [panel_ram.cpp](src/panel_ram.cpp), [panel_coverage.cpp](src/panel_coverage.cpp) |

Se você quer compreender ou contribuir com o código, comece pelo **[guia de leitura por módulo](docs/leitura-do-codigo.md)**. Ele explica a jornada de uma instrução, do opcode até a CPU, o barramento e as ferramentas de análise.

## Validação

O RetroLab usa programas sintéticos originais, casos de CPU, barramento, periféricos, pixel rendering, debugger e descoberta automática. A validação local da v0.8.0 no macOS aprovou os 19 testes do CTest com Studio. A v0.9.1 foi validada em Linux headless (16 testes, incluindo RetroMod e CLI); a validação do Studio no Mac aprovou 21 testes na 0.9.1. A 0.9.2 acrescenta um teste da origem literal de recursos e amplia o smoke test do editor visual. A suíte headless inclui o mixer, a temporização Direct Sound e os quatro PSG. O workflow de CI executa a suíte headless sem SDL, ROM comercial ou BIOS.

O detector é testado com coordenadas independentes, coordenadas acopladas, escritas condicionais a direções e formatos de ponto fixo alternativos. Existe ainda um replay opcional usando uma ROM local fornecida pelo usuário, sem uma tabela prévia de endereços.

Esses resultados não significam compatibilidade total com o catálogo de GBA. A precisão temporal é aproximada, e o projeto permanece em alpha.

### Salvamento em jogo (EEPROM)

A gravação EEPROM e SRAM durante a sessão está disponível. O teste opcional
`save_game` verifica Save & Continue e Save & Quit com uma ROM local
fornecida pelo usuário, sem distribuir arquivos de jogo. Salvamento
persistente em arquivos entre sessões ainda está no roadmap.

## Roadmap

| Marco | Objetivo | Estado |
| --- | --- | --- |
| v0.1–v0.3 | CPU, barramento, timers, DMA e interrupções | Alpha |
| v0.4 | PPU, entrada de controle e Studio SDL3 | Alpha |
| v0.5 | Debugger e explorador de recursos gráficos | Alpha |
| v0.5.1 | Viewports widescreen nativos | Alpha |
| v0.5.2 | Descoberta automática, busca manual de RAM, testes de causalidade e refatoração de legibilidade | Alpha |
| v0.5.3 | Descoberta por todos os inputs, teste top-down e fechamento da série 0.5 | Alpha |
| v0.6.1 | Eventos Direct Sound A/B, temporização e captura limitada | Alpha |
| v0.6.2 | Mixer PCM estéreo do core | Alpha |
| v0.6.3 | Reprodução SDL3 e mute | Alpha |
| v0.6.4 | DAC e PWM conforme SOUNDBIAS, reamostragem | Alpha |
| v0.6.5 | Filtro de saída e comparação A/B | Alpha |
| v0.6.6 | Filtro adaptativo anti-imagens | Alpha |
| v0.6.7 | Text Lab: proveniência visual e edição em memória | Alpha |
| v0.6.8 | Compatibilidade: SRAM, espera de IRQ da BIOS e LZ77 | Alpha |
| v0.6.9 | Text Lab: reconhecimento visual e edição por palavra | Alpha |
| v0.6.10 | Text Lab: contraste e proteção contra preview invisível | Alpha |
| v0.6.11 | Text Origin: strings originais, replay e verificação OCR | Alpha |
| v0.6.12 | Contexto de palavras e evidência de texto pré-renderizado LZ77 | Alpha |
| v0.6.13 | PSG: dois pulsos, canal wave, ruído e mixer estéreo | Entregue |
| v0.6.14 | Audio Explorer: captura, waveform, FIFO, PSG, reprodução e WAV | [Entregue](docs/audio-v0.6.md#0614--audio-explorer) |
| v0.7 | Proveniência: rastrear ROM → RAM → VRAM → pixel | [Entregue](docs/provenance-v0.7.md) |
| v0.8 | RetroTrace temporal: snapshots, replay determinístico e alterações de memória | [Entregue](docs/timeline-v0.8.md) |
| v0.9.1 | Base RetroMod: sessão, tiles, paletas, IPS/BPS e CLI | [Alpha anterior](docs/retromod-v0.9.md) |
| v0.9.2 | RetroMod visual: recursos literais, tile bruto, patch e preview isolado | [Alpha atual](docs/retromod-v0.9.md) |
| v0.9.x | Sprites completos, dados comprimidos e fluxos de importação de arte | Em desenvolvimento |
| Futuro | RetroRecompiler para blocos ARM/THUMB e RetroNetplay experimental | Planejado |
| Futuro | [RetroLab PS1](docs/roadmap.md#future-platform-playstation): core PlayStation independente com paridade das ferramentas do GBA | Planejado |

A prioridade é aprender, preservar a arquitetura e aumentar a precisão com testes. Leia o [roadmap completo](docs/roadmap.md) para os critérios de aceitação e decisões de cada módulo.

### Limitações atuais

- Boot completo, precisão temporal de hardware e compatibilidade com jogos comerciais ainda não estão garantidos.
- A BIOS não é distribuída. Algumas rotinas têm implementação aproximada; `--vectors` permite usar uma imagem local.
- EEPROM e SRAM atualmente usam memória temporária; reiniciar ou fechar o Studio pode descartar o progresso.
- Reprodução dos seis canais (Direct Sound A/B e quatro PSG) é experimental; precisão PSG completa, saves persistentes, rastreamento causal completo, editor visual de mods, recompilação e netplay ainda não estão implementados.

O repositório contém o código, a documentação, demos originais e testes; nenhuma ROM comercial, BIOS ou arquivo de save é distribuído.

## Documentação

- [Guia para leitura do código](docs/leitura-do-codigo.md)
- [ARM7TDMI](docs/cpu-v0.2.md)
- [Hardware do GBA](docs/hardware-v0.3.md)
- [PPU e controles](docs/video-v0.4.md)
- [Debugger, Resource Explorer e Player RAM](docs/debug-v0.5.md)
- [Widescreen](docs/widescreen.md)
- [Release v0.5.3-alpha](docs/release-v0.5.3.md)
- [Plano de áudio v0.6](docs/audio-v0.6.md)
- [Roadmap e decisões arquiteturais](docs/roadmap.md)

---

<div align="center">

**RetroLab** · Um laboratório para explorar, entender e experimentar.

</div>
