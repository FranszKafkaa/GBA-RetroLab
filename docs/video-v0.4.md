# RetroLab 0.4 — vídeo e controles

## Executar

Com SDL3 3.4 ou superior e os alvos compilados conforme o README, use os comandos a seguir na raiz do projeto.

```sh
./build/cmake/retrolab_studio
./build/cmake/retrolab_studio programa.gba
./build/cmake/retrolab_studio programa.gba vetores.bin
./build/cmake/retrolab_studio --png --demo sunset.png
./build/cmake/retrolab_studio --png programa.gba quadro.png 60 vetores.bin
```

A exportação funciona sem abrir uma janela. O número do quadro começa em 1 e o padrão é 2. A imagem de vetores é opcional. O programa começa no cartucho. Se ocorrer uma falha de emulação, a janela pausa e mostra o diagnóstico no título.

| Tecla | Ação |
| --- | --- |
| O ou arrastar o arquivo | Abrir ROM |
| Espaço | Pausar ou continuar |
| N | Avançar um quadro e manter a pausa |
| − e + ou = | Selecionar 0,25×, 0,5×, 1×, 2× ou 4× |
| K | Gravar PNG de 240 × 160 no diretório de trabalho |
| Esc | Sair |
| Setas | Direcional |
| Z e X | Botões A e B |
| A e S | Botões L e R |
| Enter e Backspace | Start e Select |

A janela redimensionável usa escala inteira, centralização e amostragem pelo vizinho mais próximo. O controle de velocidade define uma meta e depende da capacidade da máquina.

## PPU

O barramento mapeia 1 KiB de paleta em 05000000, 96 KiB de VRAM em 06000000 e 1 KiB de OAM em 07000000, com espelhos. CPU e DMA acessam os mesmos dados. O registrador KEYINPUT fica em 04000130 e KEYCNT em 04000132.

A PPU lê as camadas no ciclo 960 da linha. O sinal HBlank do agendador ocorre no ciclo 1006. Na linha 160, a troca de buffers publica o quadro em `bus.video().frame()`, em ordem de linhas e com vermelho nos cinco bits inferiores. O contador `frames()` avança nessa troca. A leitura do quadro não altera o relógio.

| Modo | Camadas |
| --- | --- |
| 0 | Quatro fundos de tiles com scroll, 4 ou 8 bits por pixel |
| 1 | Dois fundos de tiles e um afim |
| 2 | Dois fundos afins |
| 3 | Bitmap direto de 240 × 160 |
| 4 | Bitmap indexado de 240 × 160 com duas páginas |
| 5 | Bitmap direto de 160 × 128 com duas páginas |

A composição usa prioridade, ordem de OAM, transparência, OBJ afim com opção de área dupla, mapeamento 1D/2D, janelas WIN0, WIN1 e OBJ, mosaico, mistura alfa, clareamento e escurecimento.

## Validação e limites

A demo Sunset contém instruções ARM originais que configuram BG2, copiam a paisagem por DMA3 e habilitam o modo 3. O primeiro quadro pode ficar incompleto durante a cópia. O teste compara o segundo quadro inteiro com o bitmap da ROM. Os demais testes exercitam pixels selecionados nos seis modos, memória, teclado, efeitos, sprites e mudanças entre linhas. O CTest também executa a exportação PNG e envia eventos de pausa, avanço e velocidade ao SDL3 com vídeo virtual.

A renderização por linha não reproduz alterações no meio de um pixel ou da mesma linha. O orçamento de sprites, a disputa de acesso à VRAM e os efeitos de borda do mosaico são aproximados. A leitura de alguns registradores de escrita devolve o valor armazenado para inspeção. Não houve comparação com um GBA físico ou validação de jogos comerciais. Não há boot completo, áudio reproduzido ou saves.

Referência técnica consultada para modos, registradores e efeitos — [GBATEK](https://rust-console.github.io/gbatek-gbaonly/).
