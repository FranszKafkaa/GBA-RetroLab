# RetroMod 0.9 — criação de mods

O primeiro incremento da série 0.9 é **headless**. A sessão mantém uma
imagem original imutável e outra editável, com undo/redo, reset,
importação atômica de patches e histórico de tamanho limitado (até 64 MiB
de diferenças; 64 transações por padrão). Não precisa de SDL nem de ROM
comercial para os testes.

## Comandos

Os offsets abaixo são **exemplos fictícios**: escolha endereços realmente
observados no Resource Lab. O formato é determinado por `.ips` ou `.bps`
na saída; na importação, pelo cabeçalho.

```sh
# Editar bytes (um ou mais pares offset/hex)
./build/cmake/retrolab mod edit base.gba mod.bps 0x100 1234 0x200 abcd

# Trocar uma cor RGB555: offset base da paleta, índice, R G B (0..31)
./build/cmake/retrolab mod color base.gba cor.bps 0x1000 3 31 12 0

# Alterar tile 8x8 bruto, 4 ou 8 bpp: 64 índices de paleta em hexadecimal,
# cada índice com dois dígitos (aqui todos 01).
./build/cmake/retrolab mod tile base.gba tile.bps 0x2000 4 "$(printf '01%.0s' {1..64})"

# Gerar patch a partir de duas imagens locais de igual tamanho
./build/cmake/retrolab mod diff base.gba modificado.gba meu-mod.bps

# Aplicar em uma NOVA cópia; o comando recusa qualquer saída já existente
./build/cmake/retrolab mod apply base.gba meu-mod.bps nova-copia.gba

# Executar a cópia modificada diretamente em memória, sem gravar ROM
./build/cmake/retrolab mod preview base.gba meu-mod.bps --steps 50
```

Offsets são decimais ou prefixados com `0x`; endereços canônicos da ROM
GBA (0x08000000–0x09FFFFFF) são convertidos para offsets. Tiles usam
índices de paleta, não cores RGB: 4bpp guarda dois pixels por byte (nibble
inferior primeiro), 8bpp guarda um. RGB555 usa a ordem nativa little-endian.
As edições são feitas apenas em recursos *brutos* de endereço conhecido:
um bloco comprimido não pode ser tratado como tiles descomprimidos.

## Formatos e segurança

- IPS: cabeçalho, registros literais/RLE, offsets de 24 bits e fim EOF;
  alterações limitadas aos primeiros 16 MiB. O offset reservado EOF é
  tratado com um registro que começa no byte anterior. IPS não verifica a
  versão original; confira-a antes de aplicar.
- BPS: cabeçalho BPS1 e ações SourceRead/TargetRead na exportação linear;
  importa também SourceCopy e TargetCopy, inclusive sobreposição válida.
  Valida CRC32 da fonte, resultado e patch antes de devolver sucesso.
- Limites: ROM até 32 MiB; exportação/importação de tamanho fixo nesse
  incremento. Arquivos truncados, CRC inválido, referências inválidas e
  expansão são rejeitados. A aplicação retorna nova imagem, sem tocar a
  original. O CLI cria exclusivamente novos arquivos.
- Exportações locais são ignoradas pelo Git. Compartilhe apenas patches
  que tenha direito de distribuir; nenhuma ROM é enviada pelo RetroLab.

Referências do formato (implementação própria):
[especificação BPS por byuu](https://floating.muncher.se/byuu/bps/bps_spec.html)
e [IPS de ZeroSoft](https://zerosoft.zophar.net/ips.php).

## Próximas etapas

O editor visual da 0.9.2 é descrito abaixo. Próximas etapas são a importação
de spritesheets completos, mapeamento de animações, recursos comprimidos e
expansão de ROM quando apropriado. Não promete edição de todo tipo de recurso
ou mod automático para qualquer jogo.

Validação inicial: 16/16 testes Linux headless e 16/16 com ASan/UBSan
(detecção de vazamentos desativada porque o sandbox não permite ptrace).
Inclui fixtures binárias independentes com CRC, rejeição de patches
malformados, roundtrip de tiles/paletas, proteção contra sobrescrita
e execução de preview por CLI. A validação posterior no macOS aprovou 21/21
testes na 0.9.1 e 22/22 na 0.9.2.


## Studio 0.9.2: edição visual

1. Abra uma ROM local e pressione `Shift+R` para observar a origem de um recurso; `Shift+M` abre RetroMod (também diretamente).
2. Clique em um pixel. Um tile de 4/8bpp só fica editável se **todos** os bytes tiverem origem ROM contígua observada, sem descompressão, preenchimento ou cadeia truncada, anterior à renderização e com valores iguais ao original. Paletas ou pixels RGB555 são verificados individualmente.
3. Clique em uma cor e depois no pixel do tile editado; `1/2`, `3/4`, `5/6` alteram os canais RGB da cor com origem confirmada. `U` desfaz, `J` refaz, `C` restaura (também reversível).
4. `L` importa IPS/BPS ou um único tile bruto `.bin`, `.4bpp`, `.8bpp` de tamanho exato. BPS valida CRC da imagem de entrada; IPS não tem checksum e deve ser usado apenas na revisão correta. `V` exporta BPS exclusivo no diretório de execução. Se existir uma pasta local `mods/`, o seletor de `L` abrirá nela; ela é ignorada pelo Git.
5. `P` inicia a ROM modificada numa máquina separada, do reset. `Shift+M` volta à máquina original pausada. O estado da partida não é transferido para a prévia e o arquivo original nunca é sobrescrito.

Não há inferência automática de uma entidade inteira ou tabela de animações. Um tile pode ser compartilhado por múltiplas cenas; use o preview antes de distribuir. Dados comprimidos ou dinâmicos permanecem somente leitura.
