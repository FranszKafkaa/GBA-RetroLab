# RetroLab 0.6.7 — Text Lab

O Text Lab investiga a representação visual do texto, sem depender do
jogo ou de tabela de caracteres específica da ROM. O mesmo mecanismo
inspeciona sprites, gráficos de HUD e elementos que não são texto.

## Uso

1. Abra uma ROM fornecida por você e pressione **T**. O Studio coleta um
   quadro e pausa. **N** coleta outro quadro; **Espaço** retoma execução.
2. Clique na parte visível de uma letra (o pixel de primeiro plano).
   O painel mostra a origem: BG regular, BG affine, OBJ ou bitmap,
   referência do tilemap/OAM/bitmap, endereço do gráfico e do pixel,
   formato e índice de paleta. A escrita CPU/DMA mais recente aparece
   quando observada e ainda compatível com o valor atual.
3. Use **Shift+clique** no fim da linha ou **[ / ]** para ampliar/reduzir
   a seleção. **Enter** inicia edição de texto. A fonte diagnóstica ASCII
   desenha uma letra por célula de 8×8 (minúsculas tornam-se maiúsculas).
4. **Enter** mostra o preview em uma cópia isolada, sem alterar a máquina.
   **Enter** novamente aplica o patch no hardware emulado. **Esc** cancela.
   **U** desfaz o último patch se os bytes ainda forem os que ele escreveu.
5. **V** edita em hexadecimal o ID do tile BG/OBJ, byte de mapa affine
   ou valor de pixel bitmap. **S** permite editar os gráficos compartilhados
   diretamente; o preview indica outros usos visíveis e pode afetar outras
   letras. **Shift+T** mantém a função anterior de interpretação ARM/THUMB.

## Evidência e limites

A origem é coletada no compositor real, junto do pixel vencedor. Nenhuma
inferência de ASCII, fonte ou endereços por ROM. Para gráficos transparentes,
a extensão tenta resolver a referência da mesma camada/sprite na memória atual;
se não é possível, a seleção é recusada. O endereço de origem DMA só é exibido
para uma transferência diretamente observada. A origem semântica de uma
string no código/ROM permanece desconhecida até investigação adicional.
O preview renderiza uma cópia com os registradores atuais; efeitos que mudam
por scanline podem aparecer diferentes. O próximo quadro real confirma.

Edição isolada de BG/OBJ usa tiles não referenciados nos mapas e objetos
ativos atuais, preferindo bytes zerados. Se não houver espaço vazio,
o preview explicita o empréstimo de dados não vazios e guarda todos os bytes
anteriores. A ROM continua intacta. O jogo pode reutilizar VRAM no próximo
quadro; finalize a inspeção com U se não quiser manter o patch. Se referências
mudam ou duas posições precisam escrever valores contraditórios, o editor recusa.
Edições de bitmap usam endereços individuais e recusam regiões sobrepostas por
outras camadas ou aliases incompatíveis. Textos de jogos têm formatos próprios,
fontes proporcionais, scripts e compressão: esta versão edita a representação
visual, **não** promete encontrar automaticamente todas as strings originais.
Não exporta ROM ou mods; essa integração pertence à proveniência/RetroMod.

Coleta por pixel desativada fora do Text Lab e em clones do Player Discovery.
Testes sintéticos incluem BG 4/8bpp, affine, OBJ, bitmap 16/8bpp, DMA, glifos
reutilizados, preview sem alterar ciclos, patch e undo, rejeição de seleção
obsoleta. O teste SDL exerce T, clique, entrada, preview, confirmação, U e Shift+T.
