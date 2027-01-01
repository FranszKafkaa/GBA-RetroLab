# RetroLab 0.7 — Resource Lab e proveniência

**Shift+R** abre o painel. Clique em um pixel na tela emulada para examinar a
camada visível, o byte de gráfico, referência ao mapa/OAM ou entrada de
paleta. Clique nos botões para alternar a fonte; J muda o byte quando o
elemento tem dois bytes. Um nó ROM clicável retorna à cobertura já existente,
no bloco que contém a origem. Um nó RAM/VRAM mostra endereço e byte atual.

A cadeia é registrada por byte em memória física, com normalização dos
espelhos de EWRAM, IWRAM, VRAM, paleta e OAM. Evidência:
- transferência real DMA, não simples comparação de valores;
- CpuSet/CpuFastSet e preenchimento conhecidos pela BIOS HLE;
- entrada LZ77 conhecida: o bloco comprimido é a origem, não um byte literal;
- LDR/STR adjacentes, alinhados, realmente executados, mesmo registrador
  e banco: a origem é observada no load, inclusive se a RAM mudou depois.

Cada nova escrita invalida a origem anterior daquele byte. Escritas de
debugger, trace desligado, reset e troca de ROM invalidam evidência.
Cópias antigas preservam a cadeia que existia no momento da leitura.
A cadeia guarda até quatro arestas e sinaliza truncamento. A consulta é
imutável e não avança o relógio. Se a memória mudou no momento ou depois
da rasterização, o painel pede um novo frame, em vez de atribuí-la à imagem.
O primeiro nó RAM pode não ter origem ROM conhecida.

Limitações da alpha: camada visível superior, não todas as contribuições
de blend; cópias sobrepostas dentro de rajadas BIOS e transformações
arbitrárias de CPU não são atribuídas; memória não observada permanece
desconhecida. Não há perfis por jogo. Não há garantia de localizar todas
as origens em todos os jogos. O Text Lab continua separado (T).
