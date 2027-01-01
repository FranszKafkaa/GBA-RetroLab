# RetroLab 0.5 — debugger e explorador de ROM

Para abrir uma ROM em pausa antes da primeira instrução, execute `./build/cmake/retrolab_studio --debug programa.gba`. Se o programa precisar de rotinas da BIOS, passe a imagem local como último argumento. Também é possível pressionar **I** e depois **O** para escolher uma ROM com o painel aberto.

## Experimento com a demo

1. Execute `./build/cmake/retrolab_studio` e pressione **I** depois que a paisagem aparecer. O painel pausa a CPU.
2. Clique na terceira célula da primeira linha. A transferência DMA3 vai de 08000080–08012C7F para 06000000. A prévia RGB555 reconstrói a paisagem diretamente dos bytes da ROM. O quadro à esquerda vem da PPU.
3. Clique na primeira célula. Ela mistura código, dados, DMA e quatro bytes sem observação. Percorra a lista com **[** e **]**. A linha selecionada mostra o endereço, a quantidade de bytes e o destino ou PC. Abaixo ficam os ciclos do primeiro e do último acesso e a contagem acumulada.
4. Pressione **R**, depois **G**, digite `08000038` e confirme com Enter. Pressione **B** e depois Espaço. A CPU para antes da instrução que inicia a cópia. **E** executa essa instrução, incluindo o DMA. **C** volta a seguir o PC. **N** avança até o próximo quadro ou breakpoint.

## Galeria de sprites

Quando a seleção contém código ou menos de 32 bytes, o painel mostra automaticamente os sprites da memória de vídeo. Os bytes da ROM continuam à direita, com a instrução decodificada para seleções de código. A galeria é independente do endereço selecionado. Ela não atribui os sprites àquela instrução.

Cada miniatura representa uma entrada OAM com pixels não transparentes e área sobre a tela original. Um personagem pode ocupar várias entradas. O zoom mostra os tiles antes de transformações afins e composição. A paleta OBJ, o endereço na VRAM e o tamanho acompanham o sprite em foco. Se a galeria estiver vazia, avance a execução com Espaço e pause de novo quando aparecerem personagens.

## Controles do painel

| Tecla ou gesto | Ação |
| --- | --- |
| I | Alternar painel e tela. Ao voltar à tela, Espaço retoma a execução |
| E, N, Espaço | Avançar uma instrução, avançar um quadro, pausar ou continuar |
| R | Reiniciar a ROM em pausa e limpar a cobertura, mantendo o breakpoint |
| G, endereço hexadecimal, Enter | Inspecionar o endereço, sem alterar o PC. Escape cancela |
| Shift+T, C | Alternar a interpretação ARM/THUMB ou voltar ao PC |
| T | Abrir Text Lab (0.6.7) |
| Clique na instrução ou B | Definir ou remover um breakpoint. B usa a primeira linha |
| Delete | Remover o breakpoint |
| H | Suspender ou retomar o registro, preservando os dados anteriores |
| Clique no mapa | Selecionar bloco e pausar |
| Clique na linha ou [ e ] | Escolher uma associação. A lista mostra quatro por vez |
| Page Up / Page Down | Percorrer os bytes em páginas de 64. Em Mac, use Fn com as setas para cima ou baixo |
| M ou clique no cabeçalho da prévia | Alternar entre sprites da VRAM e seleção da ROM |
| Clique num sprite | Ampliar ou voltar à grade |
| Vírgula e ponto | Página anterior e seguinte ou sprite anterior e seguinte no zoom |
| V | Escolher o formato manual da ROM, entre RGB555, indexado de 8 bits e tiles de 4 ou 8 bits |
| J, P | Alternar paleta BG/OBJ e percorrer bancos de 16 cores |
| K | Capturar apenas o quadro da PPU |

## Leitura das evidências

Cada bloco representa até 1/512 da ROM, arredondado para cima. Azul indica uma busca de instrução, amarelo uma leitura de dados pela CPU, verde uma leitura DMA e rosa uma combinação. Cinza indica ausência de observação, inclusive na parte inferior das células parcialmente conhecidas. A contagem inclui cada byte uma vez. As janelas espelhadas do cartucho compartilham os mesmos deslocamentos. O sinal de interrogação na desmontagem indica que não há confirmação de busca naquele endereço da ROM.

Os endereços são hexadecimais e os intervalos exibidos incluem o último byte. Uma linha resume acessos contíguos compatíveis. Os limites do acesso não provam o tamanho de um arquivo ou recurso. O destino DMA corresponde à escrita pareada no mesmo canal. Uma leitura comum não permite inferir o destino. A janela hexadecimal começa na interseção entre o bloco e o intervalo, com os bytes do bloco em verde. Blocos desconhecidos permitem ler os bytes brutos, sem atribuição automática de tipo.

A interpretação gráfica dos dados da ROM é manual. Os bitmaps usam 240 × 160 e os tiles de 8 × 8 são dispostos em 16 colunas e 16 linhas. A prévia começa na página gráfica que contém o primeiro byte exibido na janela hexadecimal. O índice zero é exibido como cor da paleta. A paleta e os índices de OAM são atuais. Uma coincidência de base de tile no destino DMA não prova uso anterior pelo sprite. Não há rastreamento de descompressão, identificação de sequências musicais ou histórico de paletas.

## Limites e validação

O Studio registra desde a abertura. A cobertura custa um byte por byte da ROM e o índice mantém até 4.096 associações por sessão. Ao atingir o limite, o mapa continua sendo atualizado e o painel sinaliza que faltam detalhes. O núcleo sem Studio não instala esse observador. Só há um breakpoint de execução por vez.

Os testes em `tests/debug_tests.cpp` cobrem acessos mistos, espelhos, pareamento DMA, repetição, prévias e limites do índice. O teste `debugger_ui` usa o SDL3 com vídeo virtual, simula um clique, salva `debugger.png` na pasta da compilação e testa um breakpoint no laço da demo.

## Player RAM

Pressione **D** durante a execução para abrir o debugger em pausa com o inspetor de RAM. Dentro do debugger, **D** alterna o inspetor e o mapa da ROM. **L** alterna a seção compacta sob a desmontagem. **U** libera a seleção manual de sprite. Os endereços são hexadecimais e os valores são decimais.

### Descoberta automática na 0.5.2–0.5.3

Jogue normalmente. A cada intervalo, o Studio copia o estado da máquina e compara dez quadros com controles diferentes. A análise roda em segundo plano. Abrir **D** em pausa também solicita uma análise do quadro atual. Aguarde o fim de **Testing copies**. O campo **Frame** informa qual quadro originou os testes. Os valores da tabela acompanham a memória ao vivo.

O detector compara a resposta dos objetos aos direcionais e botões com os valores lidos e escritos pela CPU em EWRAM e IWRAM. Considera deslocamentos de fundo, frações de pixel e pares de sprites empilhados. Examina até quatro objetos e 24 candidatos nos formatos convencionais por rodada. Se ainda faltar uma coordenada validada, testa formatos fracionários adicionais com até 12 tentativas separadas, sem consumir o orçamento da busca original. Na v0.5.3, todos os experimentos registram os acessos à RAM. Endereços que só recebem escrita ao apertar outra direção ou botão entram em um orçamento adicional de até 12 sondagens, sem substituir uma posição já confirmada. **Q** alterna entre os objetos encontrados. Um cursor, veículo ou outro objeto controlável pode responder aos mesmos comandos.

- **2/2** indica que alterar o valor em duas cópias deslocou o objeto conforme previsto em ambos os testes. Os deslocamentos são de −7 e +5 pixels. A partida em execução fica intacta. Para contar uma verificação, o deslocamento no outro eixo deve ficar dentro de um pixel, usando a mesma camada de câmera; uma posição compartilhada pelos dois eixos não é rotulada como coordenada independente.
- **1/2** indica evidência parcial. Colisões, animações e mudanças de câmera podem interferir.
- **Read PC** e **Write PC** mostram as últimas instruções observadas lendo e escrevendo o valor na amostra. Uma escrita pode ser uma cópia intermediária.
- **?** indica hipótese baseada em correlação. Isso vale para velocidade, direção, ação, vida e câmera. Um objeto próximo que reage a A ou B pode ser um NPC ou item. Uma queda de um ponto associada a contato pode indicar ameaça. O jogo pode usar os mesmos padrões para outras finalidades.
- **Unknown** indica evidência insuficiente. Sem um objeto confirmado, a interface pode mostrar valores que respondem em sentidos opostos aos direcionais. Isso também funciona em cenas em bitmap, sem confirmar a posição.

O Studio guarda candidatos locais em arquivos `.player` na pasta `players` das preferências do aplicativo, separados pelo conteúdo da ROM. O cache serve para ordenar novos testes. Cada posição precisa passar por uma nova verificação. A identificação pode falhar em jogos com troca frequente de objetos, representações incomuns de posição, controles indiretos ou instruções ainda não emuladas.

### Busca manual com Tab

Pressione **Tab** dentro de Player RAM para alternar entre a descoberta automática e a busca manual.

1. Com o jogador parado, escolha 8, 16 ou 32 bits e clique em **New Scan**. Comece com 16 bits. O programa compara posições alinhadas da EWRAM e IWRAM, sem duplicar seus espelhos.
2. Pressione Espaço, ande para a direita e pause com Espaço. Clique em **Increased**. Ande para a esquerda, pause e use **Decreased**. Se o jogo usa o sentido contrário, inverta os filtros.
3. Deixe o personagem parado por alguns quadros. Pause e use **Same** para descartar animações e contadores. **Changed** funciona quando só se sabe que o valor mudou. Cada filtro usa a amostra anterior e atualiza a referência. **Signed** interpreta valores com sinal.
4. Clique em **X** ou **Y** e depois em uma linha para acompanhar o endereço. O **[x]** remove a escolha. Os endereços fixados ficam disponíveis durante novas buscas. Reiniciar ou trocar a ROM limpa a sessão.
5. Para a altura, inicie outra busca e compare a subida e a descida de um salto. Um valor que acompanha o personagem pode ser uma cópia para desenho. A interface é de leitura e não modifica a memória do jogo.

### Comparar com um sprite

Clique no personagem na tela do debugger **antes** de iniciar a busca. Selecione **New Scan**, mova o personagem, pause e clique em **Match X** ou **Match Y**. O filtro compara o deslocamento do sprite com a mudança de cada valor de RAM, com ou sem o deslocamento das camadas de fundo habilitadas, admitindo até dois pixels de diferença no mesmo sentido. Se a entrada OAM sumir ou não houver movimento, o filtro preserva a amostra. A posição de tela indica o canto superior esquerdo do objeto, não a coordenada interna da fase.

O método é heurístico. Jogos podem trocar o número OAM, dividir o personagem em vários sprites, usar coordenadas fracionárias, guardar o estado em registradores ou desenhar tudo em bitmap. Os filtros de comparação continuam disponíveis sem sprite. Não há um par universal de endereços do jogador no GBA.

### Teste reproduzível sem perfil

O teste opcional usa uma cópia local de Super Mario Advance 2 (USA, Australia). Apenas o roteiro de botões e os quadros da amostra são específicos do jogo. Cada uma das quatro análises começa sem cache, sem endereços esperados e sem números de sprites predefinidos. Na primeira amostra há um teste adicional de −11 pixels por eixo. O teste exige resposta nos dois eixos nas quatro amostras e sucesso duplo em pelo menos três delas.

```sh
cmake --build build/cmake --target discovery_game
./build/cmake/discovery_game "Super Mario Advance 2 - Super Mario World (USA, Australia).gba"
```

O teste padrão `discovery_tests` cria seu próprio programa ARM, muda a localização dos dados e do objeto e verifica a ausência de alterações na partida, a revalidação do cache e o comportamento sem sprites.

### Regressão de coordenadas acopladas

Um programa ARM sintético usa uma única variável de RAM para os dois eixos. O teste exige que nenhum eixo seja apresentado como independente após perturbá-la. Os testes das coordenadas separadas e o replay opcional do Mario continuam funcionando.

O teste sintético também usa coordenadas em ponto fixo com 5 e 7 bits fracionários. O ramo adicional só é consultado quando a busca convencional ainda não confirmou o eixo; os resultados do replay original permanecem preservados.

### Regressão de escritas condicionais (0.5.3)

Um programa ARM original representa um personagem top-down que lê Y para desenhar,
mas só escreve a coordenada ao pressionar cima ou baixo. A busca precisa localizar
X e Y com evidência 2/2, sem alterar a máquina real. O teste adicional reproduziu
a falha na 0.5.2. A correção observa todos os experimentos, preserva a classificação
original e usa endereços novos como fallback. A comparação do replay opcional
do Mario manteve os resultados da revisão anterior nas quatro amostras. Isso não
cobre todos os gêneros ou todos os jogos comerciais.
