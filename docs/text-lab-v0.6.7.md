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


## Modo palavra 0.6.9

1. Abra com **T**, aguarde o reconhecimento local do frame pausado e clique em
   qualquer parte da palavra. A seleção visual cobre toda a caixa reconhecida,
   não apenas uma linha de células. O passe rápido é provisório e a leitura
   precisa chega em segundo plano.
2. Clique **Edit** (ou Enter), digite a substituição ASCII que caiba na caixa.
   **Preview** produz a imagem em uma cópia, **Apply** grava os dados de vídeo
   em memória e **Undo** (U) desfaz se o jogo não os tiver sobrescrito.
3. **G / Show memory details** revela endereço do tilemap/OAM, bytes e
   última instrução de escrita, quando conhecida. **C** alterna para as
   ferramentas antigas de seleção de células, inclusive Shift+clique e [ / ].

O backend macOS Vision é opcional, local e independente do jogo. A primeira
inicialização do modelo pode levar alguns segundos; o reconhecimento não
bloqueia a interface. Outros sistemas mantêm o modo manual. A confiança do
OCR não garante precisão semântica, especialmente em fontes pequenas,
idiomas e ícones misturados. Regiões de hardware ambíguas podem ser
reconhecidas sem uma edição segura. A substituição usa a fonte de diagnóstico,
não tenta reconstruir a fonte original; não modifica a string na ROM.

Teste local com Fire Emblem: a palavra START foi reconhecida em uma caixa de
34×14 pixels que cruzava 10 tiles e mais de um sprite. Substituir por STOP
mudou 243 pixels dentro da caixa, zero fora, e o desfazer restaurou exatamente
a imagem. Nenhum asset comercial foi incluído no repositório.


## Correção 0.6.10

O fundo é estimado pelo entorno da caixa OCR, não pela mediana interna:
letras densas podiam dominar a caixa e inverter a escolha de tinta, fazendo
a substituição ficar preta sobre preto. Um preview isolado de texto não vazio
que resulte inteiramente uniforme é recusado. No frame 119 do Fire Emblem,
a substituição de 2003 por TESTS mostrou 70 pixels brancos sobre o fundo
preto; a regressão START→STOP continuou alterando 243 pixels dentro e zero
fora, com undo exato. Testes sintéticos cobrem ambas as cores e a recusa.


## Text Origin 0.6.11

O modo padrão da tecla **T** agora é **Original String**. Selecione a
palavra na tela e aguarde OCR; a lista mostra ocorrências exatas ASCII ou
UTF-16LE de RAM/ROM como candidatos, com contexto e endereço. Até quatro
ocorrências por codificação/região são exibidas e até oito são testadas
em uma verificação, priorizando RAM.

Digite uma palavra de mesmo comprimento e confirme **Verify** (Enter).
A execução normal registra até 180 frames, com checkpoints a cada 30
frames e entradas de controle. O replay intacto precisa coincidir com
o quadro, ciclos, CPU e RAM pausados. Outra cópia altera os bytes
originais antes de serem lidos; a alteração precisa produzir diferença
localizada e OCR da substituição perto da seleção. **Apply** substitui
o estado pausado pelo resultado confirmado; **Undo** restaura o estado
antes da troca, enquanto não avançar. Não há edição de arquivos de ROM
ou save. O modo ROM usa uma cópia em memória.

- **G**: detalhes de memória; **B**: alterna editor visual/original;
  **C**: seleção manual de células. Não há edição gráfica escondida no
  modo de string original.
- Se a tela foi desenhada há mais tempo que a janela do replay, volte
  à tela pelo jogo e selecione logo após aparecer. Passos de instrução,
  breakpoints e alterações de memória invalidam o histórico.
- Uma string comprimida, codificação própria, imagem pronta ou palavra
  ausente na RAM/ROM pode não ser encontrada. Uma ocorrência não lida
  ou sem confirmação visual não permite aplicar. OCR é local no macOS;
  outros sistemas não confirmam automaticamente strings nesta versão.

Validação com Fire Emblem: START foi encontrado em RAM no endereço
0x0202A5D8; a rotina 0x080323DA leu a substituição antes de desenhar.
O replay no frame 2850 mostrou STOPS com a fonte original do jogo;
a RAM antes do Apply permaneceu intacta. Um teste de painel independente
também verificou o caminho usando captura de áudio ativa, sem emitir
ou distribuir áudio. Testes sintéticos cobrem RAM, ROM UTF-16LE, clone
isolado, ocorrência não lida, tamanho, histórico limitado e estado divergente.


## Contexto e texto pré-renderizado 0.6.12

A busca de strings descarta substrings dentro de outras palavras e prioriza
os vizinhos reconhecidos pelo OCR (também em UTF-16LE). Para termos de até
três caracteres, quando há vizinhos reconhecidos mas nenhum coincide,
não exibe candidatos irrelevantes. Palavras independentes de quatro ou
mais caracteres ainda podem ser verificadas como candidatos sem contexto.
Replay e OCR continuam obrigatórios antes de Apply.

O core registra eventos observados de descompressão BIOS LZ77. Quando não
há um candidato de string, o Text Lab tenta comparar a máscara completa
de uma linha OCR (ao menos três palavras) com pequenos recursos gráficos
4bpp descomprimidos da ROM durante a execução. Só exibe uma origem raster
se a correspondência de pixels for forte (94% ou mais), sem alterar
os gráficos ou afirmar que nenhuma string existe em outra parte da ROM.

Regressão local no Fire Emblem, frame 538: selecionar `and` não oferece
`Brigand` nem a mensagem de diagnóstico de alocação. A legenda completa
corresponde a 100% da máscara do bloco LZ77 em 0x085E9D4C, que o jogo
descomprime para 0x02000018 (2048 bytes). O painel indica **Matching
pre-rendered text graphic**, e o modo original não aplica alterações.
A edição comprovada de START → STOPS continua funcionando.
