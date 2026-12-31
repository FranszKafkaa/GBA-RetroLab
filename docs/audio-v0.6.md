# RetroLab 0.6 — Audio Explorer

## Objetivo

Ouvir e investigar o áudio gerado pelo hardware emulado, com captura e inspeção
reproduzíveis, sem tornar o core dependente do SDL3. A 0.6 começa pelo Direct Sound
(FIFO A/B) e mantém uma fronteira explícita entre áudio observado, dados de origem
conhecida e formatos desconhecidos.

## 0.6.1 entregue (alpha)

- [`include/retrolab/audio.hpp`](../include/retrolab/audio.hpp) define
  `DirectSoundEvent`: ciclo emulado, canal, timer, PCM assinado, ocupação da
  FIFO, underflow e indicação de nova requisição DMA.
- [`src/audio.cpp`](../src/audio.cpp) consome os samples e mantém a captura
  opcional e limitada. [`src/hardware.cpp`](../src/hardware.cpp) calcula os
  instantes de overflow de cada timer, incluindo prescaler/cascata. A fila
  mescla eventos em ordem cronológica; em empate, timer 0 antes de timer 1,
  FIFO A antes de B para o mesmo timer.
- `Bus::set_direct_sound_capture(true)` inicia uma janela de observação;
  `direct_sound_events()` retorna uma visão da janela (válida apenas até
  alteração do buffer). `clear_direct_sound_events()` limpa eventos e contador
  de perdas sem alterar o tempo emulado ou a FIFO. A janela limita-se a 4096
  eventos; excedentes são descartados e contabilizados. Não há callback para
  SDL ou arquivo, nem acesso concorrente à janela. Clones do Player Discovery
  desativam captura e nunca alimentam a máquina ativa.
- Quando a captura está desligada, o consumo em lotes mantém o estado final
  das FIFOs e pedidos DMA, evitando custo por amostra no modo sem áudio.
- O underflow retém a última amostra conforme o modelo anterior; esse caso é
  sinalizado, não afirmado como precisão física comprovada. DMA ainda é
  atendido nos pontos de serviço do core. Escritas parciais de FIFO, latência
  de barramento, PWM, resampling e mixer ainda precisam de validação própria.

### Validação local

O novo `audio_tests` usa valores PCM originais curtos, não músicas ou ROMs
comerciais. Cobre avanço grande versus um ciclo por vez, timers independentes,
ordem de eventos simultâneos, cascata, reset/master, underflow, DMA atrasado,
limite de captura e isolamento de cópias. A suíte Studio passou em 11/11; a
headless com ASan/UBSan passou em 8/8. O replay local de Mario manteve as quatro
amostras de coordenadas da 0.5.3 (não houve reprodução/captura de música).

Referências: [AGB Programming Manual, Direct Sound](https://mutantstargoat.com/~nuclear/tmp/gba_prog_manual.pdf#page=87),
[GBATEK](https://rust-console.github.io/gbatek-gbaonly/) (seções GBA Sound e Timers).

## Ponto de partida na 0.5 (histórico)

- `include/retrolab/core.hpp`: `Bus` guarda as duas FIFOs, registradores de som,
  relógio e timers. `fifo_level()` e `fifo_sample()` expõem o nível e a última
  amostra, não um fluxo PCM contínuo.
- `src/hardware.cpp`: `tick_timers()` identifica estouros; `clock_fifo()` consome
  bytes e solicita DMA de reposição. Na 0.5 os estouros eram processados em
  lotes, portanto não representavam todos os instantes de saída separadamente.
- `src/io.cpp` e `src/dma.cpp`: controles, reset das FIFOs, alimentação por CPU/DMA.
- A 0.5 não tinha mixer, captura PCM, saída sonora, identificação de instrumentos
  ou decodificação de sequências musicais. A 0.6.1 acrescenta somente os eventos.

## Etapas e critérios de aceitação

| Etapa | Entrega | Critério |
| --- | --- | --- |
| 0.6.1 (alpha entregue) | Relógio de áudio e eventos Direct Sound A/B | Teste de taxas, timer selecionado, overflow, atraso e DMA; todos os bytes consumidos aparecem na ordem, com tempo emulado, independentemente do tamanho do passo |
| 0.6.2 (próximo) | Mixer e buffer PCM estéreo do core | Silêncio ao desligar, roteamento e volume conforme registradores, sinal e saturação corretos; saída determinística para a mesma entrada e o mesmo tempo |
| 0.6.3 | Captura e reprodução SDL3 | Áudio do core consumido pela interface em fila limitada; pausa, avanço e troca de ROM não reproduzem amostras antigas; ausência de SDL não impede testes headless |
| 0.6.4 | Audio Explorer e WAV | Inspecionar A/B e mix, forma de onda, duração/taxa conhecidas, reproduzir/pausar/loop e exportar captura local; validar cabeçalho WAV e número de amostras |
| 0.6.x | PSG e recursos | Implementar e testar canais de pulso, onda e ruído conforme documentação técnica; mostrar origem de amostra apenas quando houver evidência. A proveniência causal completa fica para 0.7 |

## Arquitetura proposta

```text
CPU / bus / timers / DMA
        -> estado APU e FIFO (core, tempo emulado)
        -> mixer e buffer PCM limitado
        -> captura headless / exportador WAV
        -> Studio SDL3 / Audio Explorer
```

O core é a fonte do tempo; o dispositivo de áudio não altera o relógio emulado.
Preservar estado da APU, fase do mixer e amostra retida nas cópias da máquina.
Experimentos de Player Discovery nunca devem alimentar a fila de reprodução do
Studio, gravar arquivos nem duplicar eventos do estado real. Captura, inspeção e
exportação são operações explícitas; ferramentas de leitura não modificam o jogo.

## Próximo passo: mixer 0.6.2

Definir um formato PCM estéreo de saída e sua fase no relógio emulado, usando
os valores retidos dos canais A/B e os controles de volume, roteamento e master.
Processar alterações de registradores nos seus instantes emulados, sem acoplar
SDL ao core. Escrever testes de sinal, ganho, saturação, silêncio, taxa de
amostragem e invariância a tamanhos diferentes de avanço. Só depois conectar
a reprodução SDL3 e a captura WAV. Não distribuir áudio de jogos comerciais.

Os marcos posteriores de 0.7 (proveniência), 0.8 (replay) e 0.9 (RetroMod) devem se
beneficiar dos mesmos eventos determinísticos, sem antecipar suas implementações.
