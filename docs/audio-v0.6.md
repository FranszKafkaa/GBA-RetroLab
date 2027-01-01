# RetroLab 0.6 — Audio Explorer

## Objetivo

Ouvir e investigar o áudio gerado pelo hardware emulado, com captura e inspeção
reproduzíveis, sem tornar o core dependente do SDL3. A 0.6 começa pelo Direct Sound
(FIFO A/B) e mantém uma fronteira explícita entre áudio observado, dados de origem
conhecida e formatos desconhecidos.

## 0.6.13 — PSG quatro canais

O core inclui o dispositivo PSG (dois pulsos, Wave RAM de dois bancos e
ruído LFSR), com comprimento, envelope, sweep do primeiro pulso,
roteamento e controle de nível estéreo. O clock de oscilação usa ciclos
da CPU e sequenciador de 512 Hz; o estado continua determinístico quando
a captura está desabilitada. O mix de PSG unipolar entra no domínio do
DAC de dez bits junto ao Direct Sound, sem alterar a lógica das FIFO.
A saída padrão `filter` permanece; `clean` desativa sua etapa adaptativa
específica de FIFO enquanto há PSG audível.

Medição local do Fire Emblem: os quatro canais são acionados e roteados
durante a abertura e os controles. Na execução isolada, a contribuição
dos canais foi medida removendo apenas seu roteamento em uma cópia:
CH1 no frame 361, CH2 no 365, CH3 no 361, CH4 (ruído) no 1313.
Foram executados 3300 frames; zero amostras saturaram no PCM filtrado
nos extremos de 16 bits. Nenhum áudio do jogo foi salvo ou distribuído.

Comparação de caixa-preta com mGBA usando exclusivamente pulsos, padrão
de onda e ruído sintéticos: em ganho PSG de 100%, normalizando a escala
PCM diferente entre os emuladores, picos iguais (7680 na escala RetroLab)
e RMS aproximado. A temporização fina, peculiaridades de wave RAM,
efeitos de escritas nos envelopes, sweep e circuito analógico ainda
não são uma reprodução bit-exata do hardware.

Referências: [GBATEK — GBA Sound](https://rust-console.github.io/gbatek-gbaonly/)
e [Pan Docs — Audio Details](https://gbdev.io/pandocs/Audio_details.html).
Não há dependência do mGBA no código distribuído.

## 0.6.6 — Filtro adaptativo anti-imagens (alpha)

Na execução local de 2.340 quadros (~39 s), o pico depois do SDL foi
17.143 em escala 16-bit (52,3%), sem clipping. As 130 faltas em cada FIFO
ocorreram somente nos quadros 720–721, quando o jogo desabilitou DMA;
não justificam alterar o comportamento emulado.

O relógio Direct Sound da ROM local opera a 10.512 Hz (timer de 1.596
ciclos). O teto de informação dessa fonte é cerca de 5,26 kHz; o restante
pode conter imagens da amostragem. O modo `clean` aplica um passa-baixas
Butterworth de quarta ordem com corte a 55% da maior taxa FIFO roteada,
entre 500 Hz e 10 kHz, após o filtro da 0.6.5. Bypass quando a taxa é
desconhecida ou alta. As mudanças usam uma transição curta de 128 amostras.
O estado é exclusivo da reprodução, não muda o PCM de análise.
PSG futuro precisa de caminho de filtragem separado.

No teste sintético, para fonte 10.512 Hz, 4 kHz é preservado a mais de
95%, a imagem de 6,512 kHz cai a menos de 55% e 10,512 kHz cai abaixo de
5% da amplitude. No trecho real alinhado usado na 0.6.5, a energia
acima de 5 kHz passa de aproximadamente 0,805% a 0,158%, mantendo o RMS
praticamente igual (1.348 a 1.344). É uma opção de limpeza perceptual,
não uma reprodução exata do espectro do hardware/mGBA.

**F** alterna três perfis: `filter` (0.6.5, padrão), `raw` e `clean` (experimental).
A avaliação auditiva do usuário preferiu `filter`: o modo `clean` atenuou
demais os agudos. Portanto o corte adaptativo não é mais o padrão.
A comparação permite escolher sem baixar o volume ou alterar a ROM.

## 0.6.5 — Filtro de reconstrução de saída (alpha)

Uma comparação do mesmo trecho alinhado por correlação (sem salvar áudio)
mostrou componente DC e imagens de altas frequências que excediam a
referência mGBA. O teste silencioso do CoreAudio real a 44,1 kHz observou
301 solicitações sem falta de dados no produtor.

O Studio aplica um bloqueador DC de 20 Hz e um passa-baixas Butterworth de
segunda ordem a 10 kHz sobre o PCM emulado. Os coeficientes são calculados
a partir da transformada bilinear para 32.768 Hz; o filtro não representa
uma medição do circuito analógico físico. Cada lado tem estado independente
que persiste entre frames e é reiniciado ao limpar a fila. A captura bruta
do Bus e os experimentos de descoberta permanecem intactos.

No trecho local, a média PCM passou de -329,3 a -1,5 (referência -3,7),
e a energia acima de 8 kHz de 0,934% a 0,367% (referência 0,444%).
Isso é uma aproximação objetiva de espectro, não confirmação de qualidade
auditiva. **F** alterna entre a saída filtrada (padrão) e a bruta, sem
alterar a emulação. O título mostra o modo escolhido.

## 0.6.4 — DAC e PWM (alpha)

A comparação local de caixa-preta com a biblioteca mGBA 0.10.5 instalada
(confirmando o comportamento do mesmo tipo de core usado pelo OpenEmu)
mostrou que o jogo de teste usa `SOUNDBIAS=0x4200`: PWM de 65.536 Hz e
8 bits de resolução. O mixer anterior ignorava esses bits.

O novo mixer considera os quatro períodos de PWM (512, 256, 128 e 64 ciclos),
soma A/B no domínio de 10 bits, aplica bias, saturação e resolução de 9/8/7/6
bits. Remove a componente DC do bias e combina os instantes PWM, ponderados
pelo tempo, na interface PCM estéreo de 32.768 Hz. A filtragem analógica física
ainda não é modelada. Não há dependência de mGBA no RetroLab.

Na mesma execução local de 420 quadros, o RMS das diferenças entre amostras
consecutivas caiu de 412,1 para 359,6 (referência mGBA reamostrada: 355,3).
Não é prova de equivalência sonora: as fases de inicialização dos dois
emuladores diferem. Nenhum áudio ou material da ROM foi salvo ou publicado.
Testes sintéticos verificam os modos, ganho, roteamento, saturação,
quantização, troca de resolução e drenagem da captura sem perder fase.

## 0.6.2 e 0.6.3 entregues (histórico)

O mixer inicial usava a grade de 32.768 Hz (512 ciclos emulados por frame PCM), sem
relógio do host. Combina os valores retidos A/B, roteamento L/R, ganho de
50%/100% e master. Estouro de timer no mesmo ciclo de amostragem entra no
frame antes da mistura. A saída é PCM estéreo assinado de 16 bits, limitada
à faixa representável. Este modelo Direct Sound ainda não inclui PSG, PWM
ou filtro analógico, portanto não garante fidelidade completa.

`Bus::set_pcm_capture()` habilita a janela limitada de PCM;
`pcm_frames()` permite ler e `clear_pcm_frames()` drenar sem alterar o estado
emulado. O Studio consome a janela por quadro e a envia via `SDL_AudioStream`,
com limite de aproximadamente 100 ms de áudio pendente. O dispositivo só
começa após um pré-buffer de 40 ms; após esvaziamento, pausa e recompõe o
buffer. O título do Studio mostra `buffering` e o contador de underflows
do host (independente dos underflows das FIFOs emuladas). A captura de PCM é
desativada nos experimentos de Player Discovery. Pausa, step, breakpoint,
mute, velocidade diferente de 1x, erro de execução e troca de ROM limpam a fila.
O SDL não altera o tempo do core e uma falha de dispositivo não impede o vídeo.

### Ouvir e testar

```sh
./build/cmake/retrolab_studio --audio-test
./build/cmake/retrolab_studio caminho/para/programa.gba
```

O primeiro comando toca um bip diagnóstico original gerado por uma FIFO
emulada, sem ROM externa. A demo visual Sunset é silenciosa. Em jogo, pressione
**Y** para mute e volte à velocidade 1x para ouvir. O teste CTest `studio_audio`
usa o driver virtual SDL, passa PCM pelo mesmo caminho de reprodução e valida
pré-buffer, recuperação após esvaziamento e reset/resume sem depender de alto-falantes. A ROM local Super Mario Advance 2
produziu 175.793 frames PCM não silenciosos de 230.258 frames amostrados nos
primeiros 420 quadros de vídeo; somente as métricas foram verificadas, nenhum
áudio ou ROM foi publicado. Uma nova medição local de 420 quadros encontrou
zero underflows nas duas FIFOs emuladas, zero descartes de captura e zero
acionamentos PSG; tempo médio de 6,17 ms por quadro (máximo 6,92 ms, sem
renderização ou busca de jogador). A saída física depende do dispositivo do
usuário; a recuperação do SDL não garante ausência de estalos sob sobrecarga.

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
| 0.6.2 (alpha entregue) | Mixer e buffer PCM estéreo do core | Silêncio ao desligar, roteamento e volume conforme registradores, sinal e saturação corretos; saída determinística para a mesma entrada e o mesmo tempo |
| 0.6.3 (alpha entregue) | Captura e reprodução SDL3 | Áudio do core consumido pela interface em fila limitada; pausa, avanço e troca de ROM não reproduzem amostras antigas; ausência de SDL não impede testes headless |
| 0.6.4 (alpha) | PWM/DAC variável e reamostragem | Quatro modos e bias/clipping, teste de transição e captura determinística |
| 0.6.5 (alpha) | Filtro de saída e A/B | DC, passband, rejeição de altas frequências, estéreo e reset testados |
| 0.6.6 (alpha) | Filtro adaptativo de saída | Taxas independentes/cascata, passband e rejeição de imagens |
| 0.6.14 (alpha entregue) | Audio Explorer e WAV | Inspecionar A/B e mix, forma de onda, duração/taxa conhecidas, reproduzir/pausar/loop e exportar captura local; validar cabeçalho WAV e número de amostras |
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

## 0.6.14 — Audio Explorer

Shift+A abre o Audio Explorer. Espaço roda/pausa; P reproduz a captura, J
repete, V exporta WAV no diretório de trabalho, C limpa. O painel mantém
até quatro segundos de amostras estéreo cruas a 32768 Hz, desenha o pico
mínimo/máximo de cada coluna, apresenta a taxa observada, FIFO e underflows
de A/B e status dos quatro canais PSG. A prévia usa o filtro de reprodução;
o WAV preserva PCM cru. A captura é explícita e local, não altera a ROM.
Ao perder amostras ou trocar de ROM, descarta a sequência anterior. Não
identifica automaticamente formatos de instrumentos ou sequências
proprietárias; precisão de PSG e analógica continua experimental.

Os marcos posteriores de 0.7 (proveniência), 0.8 (replay) e 0.9 (RetroMod) devem se
beneficiar dos mesmos eventos determinísticos, sem antecipar suas implementações.
