# RetroLab 0.8 — RetroTrace Time Travel

## Usar no Studio

O histórico é gravado durante a execução normal (até 601 estados de
frame, aproximadamente 10 s, com checkpoints a cada 15 frames).

- **Shift+B**: abrir/fechar o painel.
- **[ / ]**: frame anterior/seguinte; **, / .**: 30 frames.
- **Home / End**: início/fim; clique na barra ou nos botões para navegar.
- **Espaço / N**: continuar a execução a partir do estado escolhido. Se
  havia frames futuros, serão substituídos por uma nova ramificação.
- **G**: digitar endereço hexadecimal de EWRAM/IWRAM/VRAM/paleta/OAM;
  **V**: alternar 1/2/4 bytes; **M**: inspecionar a transição do frame
  anterior para o selecionado. A ferramenta mostra valor antes/depois,
  quantidade de escritas e alterações reais, PC/ciclo e canal DMA da
  última alteração. Não altera a máquina nem muda o cursor.
- **E**: passo por instrução. É possível voltar ao histórico de frames
  completos depois de uma parada parcial; continuar de um estado não
  registrado começa um novo histórico.

O painel apresenta o hash do estado gravado. Um replay divergente é
rejeitado e deixa o estado live intacto.

## Arquitetura

`Timeline` guarda snapshots a cada 15 frames (ROM compartilhada e
imutável, restante do estado copiado), inputs do teclado e checksums por
frame. Ao avançar ou voltar, reconstrói o estado a partir do checkpoint
mais recente, em uma máquina isolada. Compara o hash do checkpoint e de
cada frame reexecutado antes de trocar a máquina real.

O checksum canônico FNV-1a de 64 bits inclui registradores e bancos da
CPU, ROM e vetores (hash de conteúdo), RAM, SRAM/EEPROM, IRQ, timers,
DMA, FIFO, fase e acumuladores PWM, registradores/fase do PSG, prefetch,
latches do barramento, relógio, PPU, buffers de imagem e memória de vídeo.
Não inclui padding, endereços de ponteiro, captura opcional, trace,
cache de descoberta, nem estado de reprodução SDL. O mixer agora evolui
no relógio emulado mesmo sem captura PCM, de modo que mutar ou observar
áudio não muda o estado determinístico.

Ao procurar um endereço, replay isolado com trace detecta as escritas
reais e registra apenas mudanças lidas depois da escrita. Alias de
memória normalizado; largura e alinhamento validados. O resultado só é
retornado se o hash final confere.

## Validação

- 19/19 testes CTest com Studio no macOS, 14/14 ASan/UBSan headless.
- Fixture ARM original: retroceder, avançar, ramificar, limite de memória,
  edição externa, hash de SRAM/ROM, observar PCM sem alterar o estado,
  PC da alteração em RAM e UI SDL com seleção de frame/endereço.
- Duas ROMs locais, 660 frames em cada (Fire Emblem e Super Mario
  Advance 2): quatro seeks de cada jogo (517, 599, 647, 660), hashes
  exatamente iguais; inspeção de memória reexecutada e verificada.
- Regressão de save do Mario: Save & Continue no frame 2536, Save & Quit
  no 2779; descoberta automática nos quatro pontos manteve os resultados.
- Regressão do Text Origin no Fire Emblem: replay da string START → STOPS
  voltou a registrar leitura da origem e OCR da substituição.

## Limitações

Histórico é temporário em RAM, não save state persistente ou execução
reversa por instrução. Mudanças externas de ROM/RAM, troca de ROM e
execução a partir de um ponto parcial não gravado iniciam nova história.
A evidência observacional do debugger e áudio host são reiniciados ao
buscar um frame, para não apresentar dados do futuro descartado. Não
há promessa de compatibilidade universal ou fidelidade analógica perfeita.
Nenhuma ROM, BIOS, save, áudio ou gráfico de jogo é distribuído.
