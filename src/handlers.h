/**
 * @file handlers.h
 * @brief Funções que executam cada instrução (referenciadas em opcodes.c).
 *
 * Todas têm a assinatura Handler (opcodes.h). Cada handler avança o pc da
 * instrução que executou; os que trocam de frame (invoke, return, athrow)
 * retornam sem mexer no frame antigo.
 */
#ifndef HANDLERS_H
#define HANDLERS_H

#include "runtime.h"

#define HANDLER(name) void name(VM *vm, Frame *f, u1 op)

/* interpreter.c: constantes, load/store, pilha, aritmética, conversões,
 * comparações, desvios e switches */
HANDLER(op_nop);
HANDLER(op_aconst_null);
HANDLER(op_iconst);
HANDLER(op_lconst);
HANDLER(op_fconst);
HANDLER(op_dconst);
HANDLER(op_bipush);
HANDLER(op_sipush);
HANDLER(op_ldc);
HANDLER(op_ldc2_w);
HANDLER(op_load);
HANDLER(op_load_n);
HANDLER(op_store);
HANDLER(op_store_n);
HANDLER(op_pop);
HANDLER(op_pop2);
HANDLER(op_dup);
HANDLER(op_dup_x1);
HANDLER(op_dup_x2);
HANDLER(op_dup2);
HANDLER(op_dup2_x1);
HANDLER(op_dup2_x2);
HANDLER(op_swap);
HANDLER(op_math);
HANDLER(op_iinc);
HANDLER(op_convert);
HANDLER(op_lcmp);
HANDLER(op_fcmp);
HANDLER(op_dcmp);
HANDLER(op_if);
HANDLER(op_if_icmp);
HANDLER(op_if_acmp);
HANDLER(op_ifnull);
HANDLER(op_goto);
HANDLER(op_goto_w);
HANDLER(op_jsr);
HANDLER(op_jsr_w);
HANDLER(op_ret);
HANDLER(op_tableswitch);
HANDLER(op_lookupswitch);
HANDLER(op_wide);
HANDLER(op_monitor);
HANDLER(op_unsupported);

/* heap.c: objetos e arrays */
HANDLER(op_new);
HANDLER(op_newarray);
HANDLER(op_anewarray);
HANDLER(op_multianewarray);
HANDLER(op_arraylength);
HANDLER(op_getfield);
HANDLER(op_putfield);
HANDLER(op_xaload);
HANDLER(op_xastore);

/* method_area.c: campos estáticos */
HANDLER(op_getstatic);
HANDLER(op_putstatic);

/* frames.c: chamadas, retorno e exceções */
HANDLER(op_invokevirtual);
HANDLER(op_invokespecial);
HANDLER(op_invokestatic);
HANDLER(op_invokeinterface);
HANDLER(op_invokedynamic);
HANDLER(op_return);
HANDLER(op_athrow);

/* native.c: verificação de tipos */
HANDLER(op_instanceof);
HANDLER(op_checkcast);

#endif
