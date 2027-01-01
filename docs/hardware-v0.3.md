# RetroLab 0.3 — CPU e periféricos

## Como validar

Execute `./scripts/test.sh` ou rode o CTest conforme o README. O alvo
`hardware_tests` gera pequenos programas ARM e THUMB em memória. Eles começam
no endereço do cartucho, sem cabeçalho de boot. Os vetores de teste são originais.
O código e os resultados esperados estão em [hardware_tests.cpp](../tests/hardware_tests.cpp).

| Grupo | O que verifica |
| --- | --- |
| cpu_transfers | Pilha, BL, registradores altos, sinal, indexação, SWP e transferências múltiplas |
| modes | Multiplicações longas, MRS/MSR, troca de bancos e entrada de exceções |
| thumb_exception_return | SWI, instrução indefinida e retorno a THUMB por LDM e MOVS |
| timer_irq | IE, IF, IME, reconhecimento de IRQ, retorno por SUBS, divisor e cascata de quatro timers |
| dma_programs | Cópias de 16 e 32 bits, IRQ por canal, repetição, recarga do destino, HBlank, VBlank e comparação de linha |
| timing | Acessos sequenciais, WAITCNT, janelas de ROM e leitura sem efeitos |
| sound_dma | DMA1/2 para FIFO A/B, leitura por timer, reposição, ordem dos bytes e reset |
| capture_dma | DMA3 em 160 linhas e desativação na linha 162 |
| cart_dma | Sinal externo do cartucho, contagem e IRQ ao concluir |
| priority_dma | DMA0 interrompe DMA3 durante HBlank e DMA3 retoma a cópia |
| prefetch | Oito meias palavras de instruções e espelhos da RAM |
| vector_protection | Leitura protegida dos vetores, inspeção direta e branch para a próxima instrução |

## Contrato do núcleo

Use `Cpu::set_cpsr` para trocar o modo, pois o método troca também R13/R14 e,
quando entra ou sai de FIQ, R8 a R12. System e User compartilham o banco.
A CPU trata SWI e instruções indefinidas e consulta IRQ antes da busca.
A API `exception` também permite injetar reset, aborts e FIQ. Acesso a endereço
sem mapeamento continua gerando erro de diagnóstico. Não há tradução automática
dessas falhas para aborts. O GBA não tem coprocessador ARM.

O relógio de 64 bits avança com os acessos da CPU e do DMA e com custos
internos de instruções. O agendador divide o tempo nas transições de linha e
HBlank. Calcula em lote quantos estouros de timer ocorreram no intervalo,
inclusive quando há recargas sucessivas. Cada linha dura 1232 ciclos. VBlank
começa na linha 160 de 228. O modelo usa o ciclo 1006 para ativar HBlank.
Os canais DMA pendentes são atendidos em ordem de canal nas fronteiras das
instruções. Uma requisição de maior prioridade também pode suspender uma cópia
entre duas unidades e o canal suspenso retoma do endereço seguinte. Ao avançar o relógio manualmente sem CPU, chame
`service_dma(pc, ordinal)` para atender os pedidos enfileirados.

| Endereço MMIO | Função |
| --- | --- |
| 04000000, 04000004–07 | DISPCNT armazenado, DISPSTAT e VCOUNT |
| 04000082–85, 040000A0–A7 | Controle Direct Sound, habilitação global e FIFO A/B |
| 040000B0–DF | DMA0 a DMA3, imediato, HBlank/VBlank, FIFO, captura e DRQ |
| 04000100–0F | TM0 a TM3, recarga, divisores, cascata e IRQ |
| 04000200–05, 04000208 | IE, IF com limpeza por escrita de 1, WAITCNT e IME |

O bit 14 de WAITCNT habilita a antecipação de até oito unidades de 16 bits
durante ciclos livres. O modelo contabiliza tempo e ocupação, sem criar eventos
de leitura especulativa. Leituras da região de vetores feitas de fora dela
devolvem a última palavra de instrução buscada ali. O debugger mantém acesso
direto com `peek`. EWRAM e IWRAM têm espelhos nas respectivas regiões.

### Open bus (correção na 0.6.6)

Leituras de dados CPU das regiões sem memória física (0x00004000–0x01FFFFFF
e 0x10000000–0xFFFFFFFF) devolvem uma aproximação do prefetch interno ARM/THUMB.
Escritas são ignoradas e continuam visíveis no trace. O acesso de depuração
`peek` e fetches não mapeados continuam estritos. O subtipo IWRAM considera
o caso comum do pipeline (não todo latch alterado por LDR/DMA).
O comportamento de DMA e MMIO não utilizados permanece limitado.

O teste opcional `save_game` reproduz ambas as opções de salvamento do Mario
sem gravar arquivos:

```sh
cmake --build build/cmake --target save_game
./build/cmake/save_game caminho/para/programa.gba
```

O teste real registrou as gravações EEPROM e a continuação da execução.
Persistência em arquivo continua uma etapa separada. Ver seção "Reading
from Unused Memory" no GBATEK para o comportamento de barramento.

As duas filas de 32 bytes consomem uma amostra por estouro do timer escolhido.
Quando restam até 16 bytes, o DMA configurado repõe quatro palavras.
`fifo_level` e `fifo_sample` permitem conferir o nível e o último byte.
A captura percorre as linhas 2 a 161 usando endereços mapeados. Para testar
um cartucho externo, chame `gamepak_drq()` antes de cada unidade DMA3 e
execute um passo da CPU ou `service_dma`.

## Compatibilidade 0.6.8

- SRAM de 32 KiB reconhecida pelas assinaturas de biblioteca `SRAM_V` e
  `SRAM_F_V`; espelhos da área de save e wait states de WAITCNT. Leituras
  largas repetem o byte e escritas largas usam o byte baixo (aproximação).
  O conteúdo começa em 0xFF e é copiado junto do barramento nas experiências.
- IntrWait e VBlankIntrWait (SWI 0x04/0x05): o chamador fica suspenso
  enquanto hardware e DMA avançam e o handler IRQ do jogo atualiza o campo
  de confirmação de interrupções em IWRAM. O estado de espera pertence ao
  snapshot da CPU.
- LZ77UnCompWram e LZ77UnCompVram (SWI 0x11/0x12): literais, referências
  sobrepostas e escritas de 16 bits para o destino VRAM. Temporização
  aproximada, com validação de cabeçalho e distância.
- Validação local com Fire Emblem: abertura, menu New Game, seleção de slot
  e tela de informações pessoais alcançados em 1500 frames. Nenhuma ROM,
  captura do jogo ou arquivo de save incluído.
- SRAM e EEPROM continuam restritas à sessão; Flash e persistência em
  arquivos ainda não implementadas.

## Limites da alpha

O tempo de pipeline, prefetch, IRQ e timers é aproximado. Pedidos simultâneos
de uma mesma fonte podem ser agrupados até o atendimento. O DRQ é um sinal
injetado pelo hospedeiro. Não há câmera, renderização, reprodução de áudio
ou emulação completa de open bus. Campos DMA de escrita retornam zero na leitura.
Casos imprevisíveis de operandos ARM podem gerar erro. Os testes são
sintéticos e não certificam compatibilidade com jogos ou hardware físico.

Referência técnica consultada para os formatos THUMB, tempos de acesso e
registradores de hardware — [GBATEK](https://rust-console.github.io/gbatek-gbaonly/).
