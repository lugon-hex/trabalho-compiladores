#include "mips.h"

#include "erros.h"
#include "tabela.h"

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    ARMAZENAMENTO_GLOBAL,
    ARMAZENAMENTO_FRAME,
    ARMAZENAMENTO_PARAM_ARRAY
} TipoArmazenamento;

typedef struct {
    const NoAST *declaracao;
    int deslocamento;
} EntradaLayout;

typedef struct {
    char nome[64];
    bool ehArray;
    TipoArmazenamento armazenamento;
    int deslocamento;
} Vinculo;

typedef struct {
    FILE *saida;
    EntradaLayout *layout;
    size_t qtdLayout;
    size_t capacidadeLayout;
    Vinculo *vinculos;
    size_t qtdVinculos;
    size_t capacidadeVinculos;
    size_t qtdGlobais;
    int bytesLocais;
    int proximoRotulo;
    int rotuloEpilogo;
    bool falhou;
} Gerador;

static void reportarErroGeracao(Gerador *g, int linha,
                                const char *mensagem, const char *detalhe) {
    reportarErro(FASE_CODIGO, linha, mensagem, detalhe);
    g->falhou = true;
}

static bool reservarMemoria(void **dados, size_t *capacidade,
                           size_t quantidade, size_t tamanhoItem) {
    if (quantidade <= *capacidade) return true;

    size_t novaCapacidade = *capacidade == 0 ? 16 : *capacidade;
    while (novaCapacidade < quantidade) {
        if (novaCapacidade > SIZE_MAX / 2) return false;
        novaCapacidade *= 2;
    }
    if (tamanhoItem != 0 && novaCapacidade > SIZE_MAX / tamanhoItem) {
        return false;
    }

    void *novo = realloc(*dados, novaCapacidade * tamanhoItem);
    if (novo == NULL) return false;
    *dados = novo;
    *capacidade = novaCapacidade;
    return true;
}

static bool adicionarVinculo(Gerador *g, const char *nome, bool ehArray,
                             TipoArmazenamento armazenamento, int deslocamento,
                             int linha) {
    if (!reservarMemoria((void **)&g->vinculos, &g->capacidadeVinculos,
                         g->qtdVinculos + 1, sizeof(*g->vinculos))) {
        reportarErroGeracao(g, linha,
                            "Memoria insuficiente para gerar codigo",
                            nome);
        return false;
    }

    Vinculo *vinculo = &g->vinculos[g->qtdVinculos++];
    snprintf(vinculo->nome, sizeof(vinculo->nome), "%s", nome);
    vinculo->ehArray = ehArray;
    vinculo->armazenamento = armazenamento;
    vinculo->deslocamento = deslocamento;
    return true;
}

static bool adicionarLayout(Gerador *g, const NoAST *declaracao,
                            int deslocamento) {
    if (!reservarMemoria((void **)&g->layout, &g->capacidadeLayout,
                         g->qtdLayout + 1, sizeof(*g->layout))) {
        reportarErroGeracao(g, declaracao->linha,
                            "Memoria insuficiente para gerar codigo",
                            declaracao->nome);
        return false;
    }

    g->layout[g->qtdLayout].declaracao = declaracao;
    g->layout[g->qtdLayout].deslocamento = deslocamento;
    g->qtdLayout++;
    return true;
}

static int encontrarDeslocamento(const Gerador *g, const NoAST *declaracao) {
    for (size_t i = 0; i < g->qtdLayout; i++) {
        if (g->layout[i].declaracao == declaracao) {
            return g->layout[i].deslocamento;
        }
    }
    return INT_MIN;
}

static Vinculo *buscarVinculo(Gerador *g, const char *nome) {
    for (size_t i = g->qtdVinculos; i > 0; i--) {
        if (strcmp(g->vinculos[i - 1].nome, nome) == 0) {
            return &g->vinculos[i - 1];
        }
    }
    return NULL;
}

static bool alocarLocal(Gerador *g, const NoAST *declaracao) {
    long long tamanho = declaracao->ehArray
        ? (long long)declaracao->valor * 4
        : 4;

    if (tamanho <= 0 || tamanho > INT_MAX ||
        (long long)g->bytesLocais + tamanho > INT_MAX) {
        reportarErroGeracao(g, declaracao->linha,
                            "Tamanho de quadro de pilha excede o limite",
                            declaracao->nome);
        return false;
    }

    g->bytesLocais += (int)tamanho;
    return adicionarLayout(g, declaracao, -g->bytesLocais);
}

static void coletarLayoutComando(Gerador *g, const NoAST *comando);

static void coletarLayoutBloco(Gerador *g, const NoAST *bloco) {
    if (bloco == NULL) return;

    for (const NoAST *decl = bloco->filho[0]; decl != NULL;
         decl = decl->irmao) {
        if (decl->kind == NO_DECL_VAR && !alocarLocal(g, decl)) return;
    }
    for (const NoAST *cmd = bloco->filho[1]; cmd != NULL;
         cmd = cmd->irmao) {
        coletarLayoutComando(g, cmd);
        if (g->falhou) return;
    }
}

static void coletarLayoutComando(Gerador *g, const NoAST *comando) {
    if (comando == NULL || g->falhou) return;

    switch (comando->kind) {
        case NO_COMPOSTO:
            coletarLayoutBloco(g, comando);
            break;
        case NO_IF:
            coletarLayoutComando(g, comando->filho[1]);
            coletarLayoutComando(g, comando->filho[2]);
            break;
        case NO_WHILE:
            coletarLayoutComando(g, comando->filho[1]);
            break;
        default:
            break;
    }
}

static bool prepararLayoutFuncao(Gerador *g, const NoAST *funcao) {
    g->qtdLayout = 0;
    g->bytesLocais = 0;

    int qtdParametros = 0;
    for (const NoAST *p = funcao->filho[0]; p != NULL; p = p->irmao) {
        qtdParametros++;
    }

    int indice = 0;
    for (const NoAST *p = funcao->filho[0]; p != NULL; p = p->irmao) {
        long long deslocamento = 8LL + 4LL * (qtdParametros - 1 - indice);
        if (deslocamento > INT_MAX ||
            !adicionarLayout(g, p, (int)deslocamento)) {
            if (!g->falhou) {
                reportarErroGeracao(g, p->linha,
                                    "Quantidade de parametros excede o limite",
                                    funcao->nome);
            }
            return false;
        }
        indice++;
    }

    coletarLayoutBloco(g, funcao->filho[1]);
    if (g->falhou) return false;

    long long alinhado = ((long long)g->bytesLocais + 7) & ~7LL;
    if (alinhado > INT_MAX) {
        reportarErroGeracao(g, funcao->linha,
                            "Tamanho de quadro de pilha excede o limite",
                            funcao->nome);
        return false;
    }
    g->bytesLocais = (int)alinhado;
    return true;
}

static void ajustarPilha(Gerador *g, int quantidade, bool alocar) {
    if (quantidade == 0) return;

    if (quantidade <= 32767) {
        fprintf(g->saida, "    addiu $sp, $sp, %s%d\n",
                alocar ? "-" : "", quantidade);
    } else {
        fprintf(g->saida, "    li $t8, %d\n", quantidade);
        fprintf(g->saida, "    %s $sp, $sp, $t8\n",
                alocar ? "subu" : "addu");
    }
}

static void acessarPilha(Gerador *g, const char *operacao, const char *reg,
                         int deslocamento) {
    if (deslocamento >= -32768 && deslocamento <= 32767) {
        fprintf(g->saida, "    %s %s, %d($fp)\n",
                operacao, reg, deslocamento);
    } else {
        fprintf(g->saida, "    li $t8, %d\n", deslocamento);
        fprintf(g->saida, "    addu $t8, $fp, $t8\n");
        fprintf(g->saida, "    %s %s, 0($t8)\n", operacao, reg);
    }
}

static void enderecoPilha(Gerador *g, const char *reg, int deslocamento) {
    if (deslocamento >= -32768 && deslocamento <= 32767) {
        fprintf(g->saida, "    addiu %s, $fp, %d\n", reg, deslocamento);
    } else {
        fprintf(g->saida, "    li $t8, %d\n", deslocamento);
        fprintf(g->saida, "    addu %s, $fp, $t8\n", reg);
    }
}

static bool adicionarVinculoDeclaracao(Gerador *g, const NoAST *decl,
                                       TipoArmazenamento armazenamento) {
    int deslocamento = encontrarDeslocamento(g, decl);
    if (deslocamento == INT_MIN) {
        reportarErroGeracao(g, decl->linha,
                            "Declaracao sem posicao no quadro de pilha",
                            decl->nome);
        return false;
    }
    return adicionarVinculo(g, decl->nome, decl->ehArray,
                            armazenamento, deslocamento, decl->linha);
}

static void emitirEnderecoArray(Gerador *g, const Vinculo *vinculo,
                                const char *reg) {
    if (vinculo->armazenamento == ARMAZENAMENTO_GLOBAL) {
        fprintf(g->saida, "    la %s, __g_%s\n", reg, vinculo->nome);
    } else if (vinculo->armazenamento == ARMAZENAMENTO_PARAM_ARRAY) {
        acessarPilha(g, "lw", reg, vinculo->deslocamento);
    } else {
        enderecoPilha(g, reg, vinculo->deslocamento);
    }
}

static void emitirLeituraEscalar(Gerador *g, const Vinculo *vinculo) {
    if (vinculo->armazenamento == ARMAZENAMENTO_GLOBAL) {
        fprintf(g->saida, "    la $t8, __g_%s\n", vinculo->nome);
        fprintf(g->saida, "    lw $v0, 0($t8)\n");
    } else {
        acessarPilha(g, "lw", "$v0", vinculo->deslocamento);
    }
}

static void emitirEscritaEscalar(Gerador *g, const Vinculo *vinculo) {
    if (vinculo->armazenamento == ARMAZENAMENTO_GLOBAL) {
        fprintf(g->saida, "    la $t8, __g_%s\n", vinculo->nome);
        fprintf(g->saida, "    sw $v0, 0($t8)\n");
    } else {
        acessarPilha(g, "sw", "$v0", vinculo->deslocamento);
    }
}

static void gerarExpressao(Gerador *g, const NoAST *no);
static void gerarComando(Gerador *g, const NoAST *comando);
static int contarNos(const NoAST *lista);

static void gerarVariavel(Gerador *g, const NoAST *no) {
    Vinculo *vinculo = buscarVinculo(g, no->nome);
    if (vinculo == NULL) {
        reportarErroGeracao(g, no->linha,
                            "Identificador sem armazenamento associado",
                            no->nome);
        return;
    }

    if (!no->filho[0]) {
        if (vinculo->ehArray) {
            emitirEnderecoArray(g, vinculo, "$v0");
        } else {
            emitirLeituraEscalar(g, vinculo);
        }
        return;
    }

    gerarExpressao(g, no->filho[0]);
    fprintf(g->saida, "    sll $t0, $v0, 2\n");
    emitirEnderecoArray(g, vinculo, "$t1");
    fprintf(g->saida, "    addu $t1, $t1, $t0\n");
    fprintf(g->saida, "    lw $v0, 0($t1)\n");
}

static void gerarChamada(Gerador *g, const NoAST *no) {
    int quantidade = contarNos(no->filho[0]);
    if (quantidade > INT_MAX / 4) {
        reportarErroGeracao(g, no->linha,
                            "Quantidade de argumentos excede o limite",
                            no->nome);
        return;
    }

    for (const NoAST *arg = no->filho[0]; arg != NULL; arg = arg->irmao) {
        gerarExpressao(g, arg);
        fprintf(g->saida, "    addiu $sp, $sp, -4\n");
        fprintf(g->saida, "    sw $v0, 0($sp)\n");
        if (g->falhou) return;
    }

    fprintf(g->saida, "    jal __fn_%s\n", no->nome);
    fprintf(g->saida, "    nop\n");
    ajustarPilha(g, quantidade * 4, false);
}

static void gerarOperacaoBinaria(Gerador *g, const NoAST *no) {
    gerarExpressao(g, no->filho[0]);
    fprintf(g->saida, "    addiu $sp, $sp, -4\n");
    fprintf(g->saida, "    sw $v0, 0($sp)\n");

    gerarExpressao(g, no->filho[1]);
    fprintf(g->saida, "    move $t1, $v0\n");
    fprintf(g->saida, "    lw $t0, 0($sp)\n");
    fprintf(g->saida, "    addiu $sp, $sp, 4\n");

    switch (no->op) {
        case OP_MAIS:
            fprintf(g->saida, "    addu $v0, $t0, $t1\n");
            break;
        case OP_MENOS:
            fprintf(g->saida, "    subu $v0, $t0, $t1\n");
            break;
        case OP_VEZES:
            fprintf(g->saida, "    mul $v0, $t0, $t1\n");
            break;
        case OP_DIVISAO:
            fprintf(g->saida, "    div $t0, $t1\n");
            fprintf(g->saida, "    mflo $v0\n");
            break;
        case OP_MENOR:
            fprintf(g->saida, "    slt $v0, $t0, $t1\n");
            break;
        case OP_MENOR_IGUAL:
            fprintf(g->saida, "    slt $v0, $t1, $t0\n");
            fprintf(g->saida, "    xori $v0, $v0, 1\n");
            break;
        case OP_MAIOR:
            fprintf(g->saida, "    slt $v0, $t1, $t0\n");
            break;
        case OP_MAIOR_IGUAL:
            fprintf(g->saida, "    slt $v0, $t0, $t1\n");
            fprintf(g->saida, "    xori $v0, $v0, 1\n");
            break;
        case OP_IGUAL:
            fprintf(g->saida, "    xor $v0, $t0, $t1\n");
            fprintf(g->saida, "    sltiu $v0, $v0, 1\n");
            break;
        case OP_DIFERENTE:
            fprintf(g->saida, "    xor $v0, $t0, $t1\n");
            fprintf(g->saida, "    sltu $v0, $zero, $v0\n");
            break;
    }
}

static void gerarExpressao(Gerador *g, const NoAST *no) {
    if (no == NULL || g->falhou) return;

    switch (no->kind) {
        case NO_LITERAL:
            fprintf(g->saida, "    li $v0, %d\n", no->valor);
            break;
        case NO_VAR:
            gerarVariavel(g, no);
            break;
        case NO_CHAMADA:
            gerarChamada(g, no);
            break;
        case NO_OP_BINARIO:
            gerarOperacaoBinaria(g, no);
            break;
        case NO_ATRIBUICAO: {
            const NoAST *destino = no->filho[0];
            Vinculo *vinculo = destino != NULL && destino->kind == NO_VAR
                ? buscarVinculo(g, destino->nome)
                : NULL;
            if (vinculo == NULL) {
                reportarErroGeracao(g, no->linha,
                                    "Destino de atribuicao sem armazenamento",
                                    destino != NULL ? destino->nome : NULL);
                break;
            }

            if (destino->filho[0] != NULL) {
                gerarExpressao(g, destino->filho[0]);
                fprintf(g->saida, "    sll $t0, $v0, 2\n");
                emitirEnderecoArray(g, vinculo, "$t1");
                fprintf(g->saida, "    addu $t1, $t1, $t0\n");
                fprintf(g->saida, "    addiu $sp, $sp, -4\n");
                fprintf(g->saida, "    sw $t1, 0($sp)\n");
                gerarExpressao(g, no->filho[1]);
                fprintf(g->saida, "    lw $t0, 0($sp)\n");
                fprintf(g->saida, "    addiu $sp, $sp, 4\n");
                fprintf(g->saida, "    sw $v0, 0($t0)\n");
            } else {
                gerarExpressao(g, no->filho[1]);
                if (vinculo->ehArray) {
                    reportarErroGeracao(g, destino->linha,
                                        "Atribuicao a vetor requer indice",
                                        destino->nome);
                } else {
                    emitirEscritaEscalar(g, vinculo);
                }
            }
            break;
        }
        default:
            reportarErroGeracao(g, no->linha,
                                "Expressao nao suportada na geracao MIPS",
                                NULL);
            break;
    }
}

static int novoRotulo(Gerador *g) {
    return g->proximoRotulo++;
}

static void gerarBloco(Gerador *g, const NoAST *bloco) {
    size_t vinculosAnteriores = g->qtdVinculos;

    for (const NoAST *decl = bloco->filho[0]; decl != NULL;
         decl = decl->irmao) {
        if (decl->kind == NO_DECL_VAR &&
            !adicionarVinculoDeclaracao(g, decl, ARMAZENAMENTO_FRAME)) {
            g->qtdVinculos = vinculosAnteriores;
            return;
        }
    }

    for (const NoAST *comando = bloco->filho[1]; comando != NULL;
         comando = comando->irmao) {
        gerarComando(g, comando);
        if (g->falhou) break;
    }

    g->qtdVinculos = vinculosAnteriores;
}

static void gerarComando(Gerador *g, const NoAST *comando) {
    if (comando == NULL || g->falhou) return;

    switch (comando->kind) {
        case NO_COMPOSTO:
            gerarBloco(g, comando);
            break;
        case NO_IF: {
            int rotuloElse = novoRotulo(g);
            int rotuloFim = novoRotulo(g);
            gerarExpressao(g, comando->filho[0]);
            fprintf(g->saida, "    beq $v0, $zero, __L%d\n", rotuloElse);
            fprintf(g->saida, "    nop\n");
            gerarComando(g, comando->filho[1]);
            if (comando->filho[2] != NULL) {
                fprintf(g->saida, "    j __L%d\n", rotuloFim);
                fprintf(g->saida, "    nop\n");
            }
            fprintf(g->saida, "__L%d:\n", rotuloElse);
            if (comando->filho[2] != NULL) {
                gerarComando(g, comando->filho[2]);
                fprintf(g->saida, "__L%d:\n", rotuloFim);
            }
            break;
        }
        case NO_WHILE: {
            int rotuloInicio = novoRotulo(g);
            int rotuloFim = novoRotulo(g);
            fprintf(g->saida, "__L%d:\n", rotuloInicio);
            gerarExpressao(g, comando->filho[0]);
            fprintf(g->saida, "    beq $v0, $zero, __L%d\n", rotuloFim);
            fprintf(g->saida, "    nop\n");
            gerarComando(g, comando->filho[1]);
            fprintf(g->saida, "    j __L%d\n", rotuloInicio);
            fprintf(g->saida, "    nop\n");
            fprintf(g->saida, "__L%d:\n", rotuloFim);
            break;
        }
        case NO_RETURN:
            if (comando->filho[0] != NULL) {
                gerarExpressao(g, comando->filho[0]);
            } else {
                fprintf(g->saida, "    move $v0, $zero\n");
            }
            fprintf(g->saida, "    j __epilogo_%d\n", g->rotuloEpilogo);
            fprintf(g->saida, "    nop\n");
            break;
        case NO_ATRIBUICAO:
        case NO_OP_BINARIO:
        case NO_VAR:
        case NO_LITERAL:
        case NO_CHAMADA:
            gerarExpressao(g, comando);
            break;
        case NO_DECL_VAR:
        case NO_DECL_FUNC:
        case NO_PARAM:
            break;
    }
}

static int contarNos(const NoAST *lista) {
    int quantidade = 0;
    for (const NoAST *no = lista; no != NULL; no = no->irmao) {
        if (quantidade == INT_MAX) return INT_MAX;
        quantidade++;
    }
    return quantidade;
}

static void gerarFuncao(Gerador *g, const NoAST *funcao) {
    if (g->falhou || !prepararLayoutFuncao(g, funcao)) return;

    size_t vinculosGlobais = g->qtdGlobais;

    for (const NoAST *param = funcao->filho[0]; param != NULL;
         param = param->irmao) {
        TipoArmazenamento armazenamento = param->ehArray
            ? ARMAZENAMENTO_PARAM_ARRAY
            : ARMAZENAMENTO_FRAME;
        if (!adicionarVinculoDeclaracao(g, param, armazenamento)) {
            g->qtdVinculos = vinculosGlobais;
            return;
        }
    }
    g->rotuloEpilogo = novoRotulo(g);
    fprintf(g->saida, "\n__fn_%s:\n", funcao->nome);
    fprintf(g->saida, "    addiu $sp, $sp, -8\n");
    fprintf(g->saida, "    sw $fp, 0($sp)\n");
    fprintf(g->saida, "    sw $ra, 4($sp)\n");
    fprintf(g->saida, "    move $fp, $sp\n");
    ajustarPilha(g, g->bytesLocais, true);

    gerarComando(g, funcao->filho[1]);
    fprintf(g->saida, "    move $v0, $zero\n");
    fprintf(g->saida, "__epilogo_%d:\n", g->rotuloEpilogo);
    fprintf(g->saida, "    move $sp, $fp\n");
    fprintf(g->saida, "    lw $fp, 0($sp)\n");
    fprintf(g->saida, "    lw $ra, 4($sp)\n");
    fprintf(g->saida, "    addiu $sp, $sp, 8\n");
    fprintf(g->saida, "    jr $ra\n");
    fprintf(g->saida, "    nop\n");

    g->qtdVinculos = vinculosGlobais;
}

static const NoAST *buscarMain(const NoAST *raiz) {
    for (const NoAST *no = raiz; no != NULL; no = no->irmao) {
        if (no->kind == NO_DECL_FUNC && strcmp(no->nome, "main") == 0) {
            return no;
        }
    }
    return NULL;
}

bool gerarCodigoMIPS(NoAST *raiz, const char *arquivoSaida) {
    Gerador g = {0};
    const NoAST *funcaoMain = buscarMain(raiz);
    if (funcaoMain == NULL) {
        reportarErro(FASE_CODIGO, 0,
                     "Programa nao declara a funcao main", NULL);
        return false;
    }
    if (funcaoMain->filho[0] != NULL) {
        reportarErro(FASE_CODIGO, funcaoMain->linha,
                     "A funcao main nao pode receber parametros", "main");
        return false;
    }

    if (arquivoSaida == NULL || arquivoSaida[0] == '\0') {
        reportarErro(FASE_CODIGO, 0,
                     "Nome do arquivo de saida MIPS invalido", NULL);
        return false;
    }

    g.saida = fopen(arquivoSaida, "w");
    if (g.saida == NULL) {
        char detalhe[256];
        snprintf(detalhe, sizeof(detalhe), "%s: %s",
                 arquivoSaida, strerror(errno));
        reportarErro(FASE_CODIGO, 0,
                     "Nao foi possivel criar o arquivo MIPS", detalhe);
        return false;
    }

    fprintf(g.saida, ".data\n.align 2\n");
    for (const NoAST *no = raiz; no != NULL; no = no->irmao) {
        if (no->kind != NO_DECL_VAR) continue;

        if (!adicionarVinculo(&g, no->nome, no->ehArray,
                              ARMAZENAMENTO_GLOBAL, 0, no->linha)) {
            break;
        }
        g.qtdGlobais = g.qtdVinculos;
        if (no->ehArray) {
            long long bytes = (long long)no->valor * 4;
            if (bytes <= 0 || bytes > INT_MAX) {
                reportarErroGeracao(&g, no->linha,
                                    "Tamanho de vetor global excede o limite",
                                    no->nome);
                break;
            }
            fprintf(g.saida, "__g_%s: .space %lld\n", no->nome, bytes);
        } else {
            fprintf(g.saida, "__g_%s: .word 0\n", no->nome);
        }
    }

    fprintf(g.saida, "\n.text\n.globl main\nmain:\n");
    fprintf(g.saida, "    jal __fn_main\n");
    fprintf(g.saida, "    nop\n");
    fprintf(g.saida, "    li $v0, 10\n");
    fprintf(g.saida, "    syscall\n");

    for (const NoAST *no = raiz; no != NULL && !g.falhou; no = no->irmao) {
        if (no->kind == NO_DECL_FUNC) {
            gerarFuncao(&g, no);
        }
    }

    if (ferror(g.saida)) {
        reportarErroGeracao(&g, 0,
                            "Falha ao escrever o arquivo MIPS",
                            arquivoSaida);
    }
    if (fclose(g.saida) != 0) {
        reportarErroGeracao(&g, 0,
                            "Falha ao fechar o arquivo MIPS",
                            arquivoSaida);
    }

    free(g.layout);
    free(g.vinculos);
    if (g.falhou && remove(arquivoSaida) != 0 && errno != ENOENT) {
        char detalhe[256];
        snprintf(detalhe, sizeof(detalhe), "%s: %s",
                 arquivoSaida, strerror(errno));
        reportarErro(FASE_CODIGO, 0,
                     "Nao foi possivel remover o arquivo MIPS incompleto",
                     detalhe);
    }
    return !g.falhou;
}
