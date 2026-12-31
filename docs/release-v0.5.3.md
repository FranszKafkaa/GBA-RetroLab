# RetroLab v0.5.3-alpha — fechamento da série 0.5

## O que mudou

- O Player Discovery agora observa leituras e escritas durante todas as variações
  de input. Se uma coordenada é escrita somente quando o jogador aperta sua
  direção correspondente, ela entra em uma busca adicional com orçamento próprio.
- Endereços previamente observados continuam sendo priorizados. Coordenadas com
  evidência 2/2 não são substituídas por hipóteses da busca adicional.
- Novo teste original top-down: Y lido para desenho e escrito apenas em cima/baixo.
  Na 0.5.2 o teste falhava em `wrong actor`; na 0.5.3 encontra os dois eixos com
  2/2, PCs observados e estado original inalterado.
- Integração contínua headless configurada em `.github/workflows/core.yml`. A
  configuração pode ser executada sem SDL, BIOS ou ROM comercial.

## Evidência local (macOS, 31/12/2026)

| Validação | Resultado |
| --- | --- |
| Build Release + Studio, `ctest --test-dir build/cmake` | 10/10 |
| Build Release headless (configuração CI) | 7/7 |
| Build headless com ASan + UBSan | 7/7 |
| Replay opcional local: Super Mario Advance 2 | 4/4 amostras com X e Y, 3/4 com ambos 2/2 |
| Comparação com o detector do commit 8aebefa | Mesmos endereços, PCs de escrita e pontuações nas 4 amostras |

| Quadro | X | Y |
| --- | --- | --- |
| 1980 | 2/2 | 2/2 |
| 2050 | 1/2 | 1/2 |
| 2250 | 2/2 | 2/2 |
| 2340 | 2/2 | 2/2 |

O replay começou sem tabela de endereços e sem cache. No quadro 1980 os dois
experimentos adicionais de deslocamento -11 pixels confirmaram eixos independentes.
Nenhuma ROM, BIOS ou dado de partida faz parte do commit.

## O que permanece experimental

A série 0.5 está fechada como **alpha**, não como promessa de compatibilidade
universal. A identificação automática pode falhar em jogos com coordenadas
acopladas, representação não observada, objetos temporários, controle indireto ou
hardware ainda não emulado. Outros atributos (velocidade, direção, ação, vida,
câmera) são hipóteses quando não há prova causal. A validação comercial cobre um
platformer local; o caso top-down é sintético. Ampliar validação real continua no
backlog. O debugger conserva os atalhos atuais, sem F1–F12.

O próximo desenvolvimento é o [Audio Explorer 0.6](audio-v0.6.md), começando pelo
relógio Direct Sound/FIFO e eventos determinísticos, antes do mixer e interface.
