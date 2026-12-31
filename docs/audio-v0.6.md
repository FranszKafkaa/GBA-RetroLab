# RetroLab 0.6 — Audio Explorer (planejamento)

## Objetivo

Ouvir e investigar o áudio gerado pelo hardware emulado, com captura e inspeção
reproduzíveis, sem tornar o core dependente do SDL3. A 0.6 começa pelo Direct Sound
(FIFO A/B) e mantém uma fronteira explícita entre áudio observado, dados de origem
conhecida e formatos desconhecidos.

## Ponto de partida na 0.5

- `include/retrolab/core.hpp`: `Bus` guarda as duas FIFOs, registradores de som,
  relógio e timers. `fifo_level()` e `fifo_sample()` expõem o nível e a última
  amostra, não um fluxo PCM contínuo.
- `src/hardware.cpp`: `tick_timers()` identifica estouros; `clock_fifo()` consome
  bytes e solicita DMA de reposição. Hoje os estouros podem ser processados em
  lotes, portanto não representam todos os instantes de saída separadamente.
- `src/io.cpp` e `src/dma.cpp`: controles, reset das FIFOs, alimentação por CPU/DMA.
- Ainda não há mixer, captura PCM, saída sonora, identificação de instrumentos
  ou decodificação de sequências musicais. Não prometer fidelidade antes dos testes.

## Etapas e critérios de aceitação

| Etapa | Entrega | Critério |
| --- | --- | --- |
| 0.6.1 | Relógio de áudio e eventos Direct Sound A/B | Teste de taxas, timer selecionado, overflow, atraso e DMA; todos os bytes consumidos aparecem na ordem, com tempo emulado, independentemente do tamanho do passo |
| 0.6.2 | Mixer e buffer PCM estéreo do core | Silêncio ao desligar, roteamento e volume conforme registradores, sinal e saturação corretos; saída determinística para a mesma entrada e o mesmo tempo |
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

## Primeiro passo da implementação

Criar um teste original e headless de FIFO com uma pequena série de valores de
amostra, temporização conhecida e mais de um overflow por chamada de avanço.
Comparar a sequência de eventos com a mesma execução em passos pequenos antes de
introduzir o mixer. Cobrir underflow, reset e reposição DMA sem depender de ROM,
BIOS, música comercial ou dispositivo de áudio. Consultar documentação técnica do
hardware para o comportamento exato antes de implementar. Usar sinais e fixtures
originais para testes automatizados; capturas de ROMs fornecidas pelo usuário
permanecem locais e não são distribuídas.

Os marcos posteriores de 0.7 (proveniência), 0.8 (replay) e 0.9 (RetroMod) devem se
beneficiar dos mesmos eventos determinísticos, sem antecipar suas implementações.
