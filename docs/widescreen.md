# Widescreen nativo

**W** percorre os três formatos sem reiniciar a ROM. A tecla funciona durante a partida, em pausa e com o debugger aberto. O título da janela informa a proporção. A opção `--aspect` deve vir antes de `--debug`, `--png` ou do caminho da ROM.

| Proporção | Colunas extras por lado | Imagem da PPU e PNG | Janela padrão |
| --- | ---: | ---: | ---: |
| 3:2 | 0 | 240 × 160 | 960 × 640 |
| 16:10 | 8 | 256 × 160 | 1024 × 640 |
| 16:9 | 22 | 284 × 160 | 1152 × 648 |

Uma imagem de 160 linhas em 16:9 precisaria de 284,44 colunas. A PPU usa 284 para manter simetria e pixels quadrados. A janela 16:9 centraliza a imagem em escala inteira com uma margem de 8 pixels físicos de cada lado e 4 acima e abaixo na escala padrão de 4×. K exporta apenas a imagem da PPU.

## Funcionamento e limites

A cada linha a PPU calcula também as posições horizontais −22 a −1 e 240 a 261. A composição usa os mapas de tiles, o scroll, as transformações afins, os sprites ativos e a paleta da linha. As janelas de fundo prolongam a máscara do pixel da borda. O framebuffer original continua independente. A troca de formato lê as colunas prontas do mesmo quadro, sem alterar registradores, temporização, câmera, controles ou colisões.

O jogo ainda decide quais objetos carregar. Nas laterais podem aparecer repetições, áreas vazias ou objetos que somem ao sair do campo original. Bitmaps sem dados extras usam a cor de fundo. O perfil de Super Mario Advance 2 (AA2E) usa a configuração das camadas para restringir o HUD à área original e deixar margens escuras em menus e no mapa onde os dados laterais não representam cenário. Esse perfil é heurístico e pode não cobrir todas as transições.

## Verificação

O teste de vídeo usa tiles, sprites nas duas bordas, um bitmap e uma transformação afim. Verifica os pixels centrais e o relógio. O teste do Studio envia três eventos W durante a pausa e verifica o retorno ao formato inicial. A ROM local de Super Mario foi usada separadamente para conferir os formatos durante uma fase com movimento horizontal. Nenhuma ROM é distribuída com os testes.
