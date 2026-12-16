#!/usr/bin/env python3
"""gen.py -- the generated ownership oracle's CELL GENERATOR (#9543 foundation).

WHAT IT IS
    A deterministic generator of small Bezel programs, one per CELL.  A cell is
    one point of a value-kind x producer x position x control-flow matrix.
    Every program runs its body 200 times (the house leak oracle) and prints
    ONE number whose value the spec decides; the generator computes that number
    from the program's own arithmetic (never from a compiler), so a run that
    leaks, frees too early, or prints the wrong value is caught.

    It is the acceptance oracle for the managed-value migration of #9543:
    `run.py` compiles and runs every cell under ASan with leak detection and
    writes a TSV; `diff.py` compares two TSVs and fails on any clean->leak, any
    ->UAF and any output change.

FAMILIES
    fnval   function values (`() -> int`): PRODUCER x POSITION x FLOW, the full
            cross product, with the cells the spec rejects PRUNED (each with
            its reason and spec section) and the cells whose flow does not
            apply to the position marked n/a.
    fnrec   a function value held in a RECORD component: the shapes of the
            R47 fn-in-record review set (/var/tmp/bezel-scratch/r47-c-fnrec/
            shapes.tsv), each one a template, crossed with the record kind and
            two flows.  SHAPES_COVERAGE maps every row of that file to a cell.
    seed    the unwind seeds of rev-c-m07 (an inline temporary argument when
            the CALLEE raises / a LATER argument raises), generalised over the
            value kind (record, owning choice, owned class, function value) and
            the argument form (inline temporary, named local).

USAGE
    scripts/ownership_gen/gen.py --out DIR [--family F ...] [--list]
        writes DIR/cells/<name>.bzl, DIR/manifest.tsv (every legal cell, its
        axes and its expected stdout), DIR/pruned.tsv (every enumerated cell
        that is NOT a legal cell, with the reason) and DIR/illegal/<name>.bzl +
        DIR/illegal.tsv (the pruned cells the spec REJECTS, as programs, for
        `run.py --illegal`: each must be rejected).  Byte-deterministic.

    No host-defined ordering is used anywhere: every table below is an
    ordered list, iteration is in list order, and no set or hash order is read.
"""
import argparse
import os
import sys

ITER = 200

# --------------------------------------------------------------------------
# Shared prelude.  Every name used by any cell lives here, so a cell differs
# from its neighbours only in Step's body (and the two callee helpers).
# --------------------------------------------------------------------------
PRELUDE = '''module OG;

class K
  public static method Seven(): int => 7;
  public static method Make(n: int, s: string): () -> int => lambda() => n + s.Length;
  public static method Call(f: () -> int): int => f();
  public static method Call2(f: () -> int, m: int): int => f() + m;
  public static method CallThrow(f: () -> int, i: int): int
    var r := f();
    if i mod 2 = 0 then
      throw new Exception("callee");
    end;
    return r;
  end CallThrow;
  public static method Thr(i: int): int
    if i mod 2 = 0 then
      throw new Exception("arg");
    end;
    return 0;
  end Thr;
  public static method RefUse(ref g: () -> int): int
    var r := g();
    g := K.Seven;
    return r;
  end RefUse;
  public static method Id<T>(a: T): T => a;
end K;

class Cell
  public V: int;
  public constructor(v: int)
    V := v;
  end constructor;
  public method Get(): int => V;
end Cell;

record RV(N: int, S: string)
  public method Get(): int => N + S.Length;
end RV;

class Src
  public F: () -> int := K.Seven;
  public property P: () -> int => F;
end Src;

class Holder
  public F: () -> int := K.Seven;
end Holder;

record FnRec(F: () -> int);
record FnRec2(F: () -> int, M: int);

choice FnBox
  Has(F: () -> int),
  Nothing;
end FnBox;
'''


def vi(i):
    """The value of `n + s.Length` with n = i and s = $"s{i}"."""
    return i + len('s%d' % i)


# --------------------------------------------------------------------------
# fnval: PRODUCERS.  (name, setup lines, expression, value(i), sources, doc)
#   sources: 'none' -- the value's §28.3 source set is empty (it captures only
#            an int and a string, which carry no borrow, or nothing at all);
#            'class' -- it captures / binds a class-typed local (`c`), so its
#            source set is {c} and §28.3's sink rule keeps it out of every
#            holder.
# Setup lines run in the same block as the use, so `n` and `s` are in scope
# (Step's locals, or the callee helper's parameters of the same names).
# --------------------------------------------------------------------------
PRODUCERS = [
    ('lam_cap', [], 'lambda() => n + s.Length', vi, 'none',
     'a lambda literal capturing an int and a string local (heap capture cells)'),
    ('lam_free', [], 'lambda() => 7', lambda i: 7, 'none',
     'a capture-free lambda literal'),
    ('mref_static', [], 'K.Seven', lambda i: 7, 'none',
     'a static method reference'),
    ('mref_record', ['var rv := new RV(n, s);'], 'rv.Get', vi, 'none',
     'a method reference over a record receiver (captured by copy, §27.6)'),
    ('mref_class', ['var c := new Cell(n + s.Length);'], 'c.Get', vi, 'class',
     'a method reference over a class receiver (source set {c})'),
    ('lam_obj', ['var c := new Cell(n + s.Length);'], 'lambda() => c.Get()', vi, 'class',
     'a lambda capturing a class-typed local (source set {c})'),
    ('call_ret', [], 'K.Make(n, s)', vi, 'none',
     'a call returning a function value (+1 owned result)'),
    ('field_read', ['var src := new Src();', 'src.F := lambda() => n + s.Length;'],
     'src.F', vi, 'none', 'a class field read (+0 borrowed)'),
    ('prop_read', ['var src := new Src();', 'src.F := lambda() => n + s.Length;'],
     'src.P', vi, 'none', 'a property getter read'),
    ('coll_read', ['var arr := new Array<() -> int>();', 'arr.Add(lambda() => n + s.Length);'],
     'arr[0]', vi, 'none', 'an Array element read'),
    ('coalesce', ['var a: (() -> int)? := null;',
                  'if n mod 2 = 0 then',
                  '  a := lambda() => n + s.Length;',
                  'end;',
                  'var b := lambda() => n + s.Length;'],
     '(a ?? b)', vi, 'none', '`??` of two function values (left null on odd iterations)'),
    ('case_bind', ['var fb := FnBox.Has(lambda() => n + s.Length);'],
     '(case fb of Has(g) => g, Nothing => K.Seven)', vi, 'none',
     'a `case` arm binding of a choice payload'),
    ('generic_T', [], 'K.Id<() -> int>(K.Make(n, s))', vi, 'none',
     'a generic method `Id<T>` instantiated at a function type, over a call result'),
    ('generic_T_lam', [], 'K.Id<() -> int>(lambda() => n + s.Length)', vi, 'none',
     'a generic method `Id<T>` at a function type, over a lambda capturing an int and a '
     'string (an empty source set: §28.3 provenance clause 1, so admitted at the '
     'set-erasing position)'),
]

# Which producers' value is a LAMBDA literal (needs parentheses before `<>`).
LAMBDA_EXPR = ('lam_cap', 'lam_free', 'lam_obj')
# Which producers equal `K.Seven` under §27.7.1 (the same static method).
EQUALS_SEVEN = ('mref_static',)

# --------------------------------------------------------------------------
# fnval: POSITIONS.  Each is (name, kind, builder, U(v, i), doc) where kind is
#   'local'  -- the value stays in a local / is consumed in the statement;
#   'holder' -- a §28.3 announcement-erasing position (a field, a record
#              component, a collection slot, a return, an `out` location):
#              admits only a value with an empty source set;
#   'callee' -- like 'holder', and the producer is formed inside a callee
#              helper (`Ret`, `OutMake`) instead of Step.
# builder(P) returns the lines of the cell body B that use expression P.
# --------------------------------------------------------------------------
def _pos_local(p):
    return ['var f := %s;' % p, 'acc := acc + f();']


def _pos_reassigned(p):
    return ['var f: () -> int := lambda() => n;', 'acc := acc + f();',
            'f := %s;' % p, 'acc := acc + f();']


def _pos_class_field(p):
    return ['var h := new Holder();', 'h.F := %s;' % p, 'acc := acc + h.F();']


def _pos_long_field(p):
    return ['lh.F := %s;' % p, 'acc := acc + lh.F();']


def _pos_record_field(p):
    return ['var r := new FnRec(%s);' % p, 'acc := acc + r.F();']


def _pos_record_with(p):
    return ['var r0 := new FnRec(K.Seven);', 'var r := r0 with(F := %s);' % p,
            'acc := acc + r0.F() + r.F();']


def _pos_array_add(p):
    return ['var xs := new Array<() -> int>();', 'xs.Add(%s);' % p, 'acc := acc + xs[0]();']


def _pos_array_set(p):
    return ['var xs := new Array<() -> int>();', 'xs.Add(K.Seven);', 'xs[0] := %s;' % p,
            'acc := acc + xs[0]();']


def _pos_array_lit(p):
    return ['var xs: Array<() -> int> := [%s];' % p, 'acc := acc + xs[0]();']


def _pos_list(p):
    return ['var xs := new List<() -> int>();', 'xs.Add(%s);' % p, 'acc := acc + xs[0]();']


def _pos_linkedlist(p):
    return ['var ll := new LinkedList<() -> int>();', 'll.AddLast(%s);' % p,
            'acc := acc + ll.First!();']


def _pos_dict_set(p):
    return ['var d := new Dictionary<string, () -> int>();', 'd["k"] := %s;' % p,
            'acc := acc + d["k"]();']


def _pos_dict_add(p):
    return ['var d := new Dictionary<string, () -> int>();', 'd.Add("k", %s);' % p,
            'acc := acc + d["k"]();']


def _pos_queue(p):
    return ['var q := new Queue<() -> int>();', 'q.Enqueue(%s);' % p, 'acc := acc + q.Peek()();']


def _pos_stack(p):
    return ['var st := new Stack<() -> int>();', 'st.Push(%s);' % p, 'acc := acc + st.Pop()();']


def _pos_capture(p):
    return ['var f := %s;' % p, 'var g := lambda() => f() + 1;', 'acc := acc + g() - 1;']


def _pos_return(_p):
    return ['acc := acc + Prog.Ret(n, s)();']


def _pos_out(_p):
    return ['Prog.OutMake(n, s, out var f);', 'acc := acc + f();']


def _pos_by_value_arg(p):
    return ['acc := acc + K.Call(%s);' % p]


def _pos_ref(p):
    return ['var f: () -> int := %s;' % p, 'acc := acc + K.RefUse(ref f);', 'acc := acc + f();']


def _pos_discard(p):
    return ['_ := %s;' % p, 'acc := acc + 1;']


def _pos_comparison(p):
    return ['var keep := lambda() => 0;',
            'if %s <> keep then' % p, '  acc := acc + 1;', 'end;',
            'if %s = K.Seven then' % p, '  acc := acc + 2;', 'end;']


POSITIONS = [
    ('local', 'local', _pos_local, lambda v, i, pr: v, 'a local initialised from the value'),
    ('reassigned', 'local', _pos_reassigned, lambda v, i, pr: i + v,
     'a function-typed local overwritten with the value (the old closure is given back)'),
    ('class_field', 'holder', _pos_class_field, lambda v, i, pr: v, 'a field of a per-step class instance'),
    ('long_field', 'holder', _pos_long_field, lambda v, i, pr: v,
     'a field of a class instance that lives across all 200 steps (overwritten each step)'),
    ('record_field', 'holder', _pos_record_field, lambda v, i, pr: v, 'a positional record component'),
    ('record_with', 'holder', _pos_record_with, lambda v, i, pr: 7 + v, 'a record component set by `with`'),
    ('array_add', 'holder', _pos_array_add, lambda v, i, pr: v, '`Array<T>.Add`'),
    ('array_set', 'holder', _pos_array_set, lambda v, i, pr: v, '`Array<T>` indexer store over an element'),
    ('array_lit', 'holder', _pos_array_lit, lambda v, i, pr: v, 'an `Array<T>` collection literal element'),
    ('list', 'holder', _pos_list, lambda v, i, pr: v, '`List<T>` (pruned: not a stdlib type)'),
    ('linkedlist', 'holder', _pos_linkedlist, lambda v, i, pr: v, '`LinkedList<T>.AddLast`'),
    ('dict_set', 'holder', _pos_dict_set, lambda v, i, pr: v, '`Dictionary<K,V>` indexer store'),
    ('dict_add', 'holder', _pos_dict_add, lambda v, i, pr: v, '`Dictionary<K,V>.Add`'),
    ('queue', 'holder', _pos_queue, lambda v, i, pr: v, '`Queue<T>.Enqueue`, left in the queue to its teardown'),
    ('stack', 'holder', _pos_stack, lambda v, i, pr: v, '`Stack<T>.Push` then `Pop`'),
    ('capture', 'local', _pos_capture, lambda v, i, pr: v, 'a local captured by a second lambda'),
    ('return', 'callee', _pos_return, lambda v, i, pr: v, 'returned from a static method'),
    ('out', 'callee', _pos_out, lambda v, i, pr: v, 'written through an `out` parameter'),
    ('by_value_arg', 'local', _pos_by_value_arg, lambda v, i, pr: v, 'a by-value (call-bounded) argument'),
    ('ref', 'local', _pos_ref, lambda v, i, pr: v + 7,
     'a local passed by `ref`; the callee invokes it, then overwrites it with `K.Seven`'),
    ('discard', 'local', _pos_discard, lambda v, i, pr: 1, 'the discard statement `_ := e;`'),
    ('comparison', 'local', _pos_comparison,
     lambda v, i, pr: 1 + (2 if pr in EQUALS_SEVEN else 0),
     'an operand of `<>` and `=` (§27.7.1 equality)'),
]

# Positions whose cell has an argument list a later argument can follow, and a
# callee that can raise: the "later argument raises" / "callee raises" flows.
LATER_ARG = {
    'by_value_arg': (['acc := acc + K.Call2(%s, K.Thr(i));'], lambda v: v),
    'record_field': (['var r := new FnRec2(%s, K.Thr(i));', 'acc := acc + r.F() + r.M;'], lambda v: v),
}
CALLEE_RAISES = {
    'by_value_arg': (['acc := acc + K.CallThrow(%s, i);'], lambda v: v),
}


# --------------------------------------------------------------------------
# FLOWS.  wrap(B, i) -> lines; value(U, i) -> the step's contribution.
# --------------------------------------------------------------------------
def _ind(lines, k=1):
    return ['  ' * k + l for l in lines]


def _flow_straight(b):
    return b


def _flow_loop(b):
    return ['for var j in 0..<3 do'] + _ind(b) + ['end;']


def _flow_try_before(b):
    return (['try', '  if i mod 3 = 0 then', '    throw new Exception("before");', '  end;']
            + _ind(b) + ['catch', '  Exception => acc := acc + 1000;', 'end;'])


def _flow_try_after(b):
    return (['try'] + _ind(b)
            + ['  if i mod 3 = 0 then', '    throw new Exception("after");', '  end;',
               'catch', '  Exception => acc := acc + 1000;', 'end;'])


def _flow_early_return(b):
    return b + ['if i mod 2 = 0 then', '  return acc;', 'end;', 'acc := acc + 1;']


def _flow_finally(b):
    return (['try', '  try'] + _ind(b, 2)
            + ['    if i mod 4 = 0 then', '      throw new Exception("fin");', '    end;',
               '  finally', '    acc := acc + 100;', '  end;',
               'catch', '  Exception => acc := acc + 1000;', 'end;'])


def _flow_try_catch(b):
    return ['try'] + _ind(b) + ['catch', '  Exception => acc := acc + 1000;', 'end;']


FLOWS = [
    ('straight', _flow_straight, lambda u, i: u),
    ('loop', _flow_loop, lambda u, i: 3 * u),
    ('try_before', _flow_try_before, lambda u, i: 1000 if i % 3 == 0 else u),
    ('try_after', _flow_try_after, lambda u, i: u + (1000 if i % 3 == 0 else 0)),
    ('early_return', _flow_early_return, lambda u, i: u if i % 2 == 0 else u + 1),
    ('finally', _flow_finally, lambda u, i: u + 100 + (1000 if i % 4 == 0 else 0)),
    # The two unwind flows apply only where LATER_ARG / CALLEE_RAISES say.
    ('later_arg_raises', _flow_try_catch, lambda u, i: 1000 if i % 2 == 0 else u),
    ('callee_raises', _flow_try_catch, lambda u, i: 1000 if i % 2 == 0 else u),
]


def _step_program(body, helpers):
    """Wrap a Step body (lines, already flow-wrapped) into a whole program."""
    out = [PRELUDE, 'class Prog']
    for h in helpers:
        out += _ind(h)
    out += ['  public static method Step(i: int, lh: Holder): int',
            '    var acc := 0;',
            '    var n := i;',
            '    var s := $"s{i}";']
    out += _ind(body, 2)
    out += ['    return acc;',
            '  end Step;',
            '  public static method Main(): int',
            '    var lh := new Holder();',
            '    var total := 0;',
            '    for var i in 0..<%d do' % ITER,
            '      total := total + Prog.Step(i, lh);',
            '    end;',
            '    Console.WriteLine(total);',
            '    return 0;',
            '  end Main;',
            'end Prog;', '']
    return '\n'.join(out)


SINK = ('§28.3 (v0.361) sink rule: a function value whose source set is non-empty '
        '(here {c}, a class-typed local) may not reach a function-typed holder')


def fnval_cells():
    """Yield (name, axes dict, program-or-None, expected-or-None, reason-or-None)."""
    for pname, psetup, pexpr, pval, psrc, _pdoc in PRODUCERS:
        for posname, poskind, posb, posu, _posdoc in POSITIONS:
            for fname, fwrap, fval in FLOWS:
                name = 'fv__%s__%s__%s' % (pname, posname, fname)
                axes = {'family': 'fnval', 'value_kind': 'fn', 'producer': pname,
                        'position': posname, 'flow': fname}
                # --- pruning: illegal per the spec (the program is still built,
                # for run.py --illegal), or not applicable (no program) ---
                illegal = None
                if posname == 'list':
                    illegal = ('illegal: stdlib §4 (Bezel_For_Code_Generation §5.4): '
                               '`List<T>` is not defined, the name is reserved; '
                               '`Array<T>` is the resizable form')
                elif psrc == 'class' and poskind in ('holder', 'callee'):
                    illegal = 'illegal: ' + SINK + ' (%s)' % posname
                if fname == 'later_arg_raises' and posname not in LATER_ARG:
                    yield name, axes, None, None, 'n/a: the position has no argument a later argument follows'
                    continue
                if fname == 'callee_raises' and posname not in CALLEE_RAISES:
                    yield name, axes, None, None, 'n/a: the position has no callee that can raise'
                    continue
                # --- build ---
                expr = pexpr
                if posname == 'comparison' and pname in LAMBDA_EXPR:
                    expr = '(%s)' % pexpr
                helpers = []
                if poskind == 'callee':
                    if posname == 'return':
                        helpers.append(['public static method Ret(n: int, s: string): () -> int']
                                       + _ind(psetup) + ['  return %s;' % expr, 'end Ret;'])
                    else:
                        helpers.append(['public static method OutMake(n: int, s: string, out o: () -> int)']
                                       + _ind(psetup) + ['  o := %s;' % expr, 'end OutMake;'])
                    b = posb(expr)
                    uval = posu
                elif fname == 'later_arg_raises':
                    tmpl, uf = LATER_ARG[posname]
                    b = list(psetup) + [l % expr if '%s' in l else l for l in tmpl]
                    uval = lambda v, i, pr, uf=uf: uf(v)
                elif fname == 'callee_raises':
                    tmpl, uf = CALLEE_RAISES[posname]
                    b = list(psetup) + [l % expr if '%s' in l else l for l in tmpl]
                    uval = lambda v, i, pr, uf=uf: uf(v)
                else:
                    b = list(psetup) + posb(expr)
                    uval = posu
                body = fwrap(b)
                prog = _step_program(body, helpers)
                if illegal:
                    yield name, axes, prog, None, illegal
                    continue
                total = 0
                for i in range(ITER):
                    total += fval(uval(pval(i), i, pname), i)
                yield name, axes, prog, str(total), None


# --------------------------------------------------------------------------
# fnrec: a function value in a RECORD component.  Record kinds:
#   body    record B1 public F: () -> int := lambda() => 1; end  (a body record
#           whose component is initialised by a capture-free lambda)
#   pos     record P1(F: () -> int)   (positional, built from the lambda)
#   nul     record N1 public F: (() -> int)? := null; end
# Each SHAPE is (name, kinds, lines(rec), value(i), doc, extra-helpers(rec)).
# `.F()` calls the component (`.F!()` for the nullable kind); `gl` is a local
# lambda capturing the step's int, so its §28.3 source set is empty.
# --------------------------------------------------------------------------
REC_PRELUDE = '''module OR;

record B1
  public F: () -> int := lambda() => 1;
  public constructor()
  end constructor;
  public method Get(): int => F();
end B1;

record P1(F: () -> int)
  public method Get(): int => F();
end P1;

record N1
  public F: (() -> int)? := null;
  public constructor()
  end constructor;
  public method Get(): int => F!();
end N1;

record O1(Inner: B1);

class RH
  public R: B1 := new B1();
end RH;

class KR
  public static method UseB(b: B1): int => b.F();
  public static method UseP(b: P1): int => b.F();
  public static method UseN(b: N1): int => b.F!();
  public static method TakeG<T>(a: T): int => 1;
  public static method MutB(ref b: B1)
    var g := lambda() => 5;
    b.F := g;
  end MutB;
  public static method MutN(ref b: N1)
    var g := lambda() => 5;
    b.F := g;
  end MutN;
  public static method SetF(ref f: () -> int, k: int)
    f := lambda() => k;
  end SetF;
  public static method SetFN(ref f: (() -> int)?, k: int)
    f := lambda() => k;
  end SetFN;
  public static method Thr(i: int): int
    if i mod 2 = 0 then
      throw new Exception("arg");
    end;
    return 0;
  end Thr;
  public static method FwdB(ref r: B1, k: int)
    KR.SetF(ref r.F, k);
  end FwdB;
  public static method FwdN(ref r: N1, k: int)
    KR.SetFN(ref r.F, k);
  end FwdN;
  public static method BuildB(): B1
    var b := new B1();
    return b;
  end BuildB;
  public static method BuildN(): N1
    var b := new N1();
    b.F := lambda() => 1;
    return b;
  end BuildN;
  public static method GenB(b: B1): IEnumerable<int>
    yield return b.F();
  end GenB;
  public static method GenN(b: N1): IEnumerable<int>
    yield return b.F!();
  end GenN;
  public static method FrameB(n: int): IEnumerable<int>
    var b := new B1();
    yield return b.F();
    b.F := lambda() => n + 9;
    yield return b.F();
  end FrameB;
  public static method FrameN(n: int): IEnumerable<int>
    var b := new N1();
    b.F := lambda() => 1;
    yield return b.F!();
    b.F := lambda() => n + 9;
    yield return b.F!();
  end FrameN;
  public static method RefFrameB(n: int): IEnumerable<int>
    var b := new B1();
    KR.SetF(ref b.F, n);
    yield return b.F();
  end RefFrameB;
  public static method RefFrameN(n: int): IEnumerable<int>
    var b := new N1();
    KR.SetFN(ref b.F, n);
    yield return b.F!();
  end RefFrameN;
  public static async method AsyncB(n: int): Task<int>
    var b := new B1();
    await Task.Delay(0);
    b.F := lambda() => n + 9;
    await Task.Delay(0);
    return b.F();
  end AsyncB;
  public static async method AsyncN(n: int): Task<int>
    var b := new N1();
    b.F := lambda() => 1;
    await Task.Delay(0);
    b.F := lambda() => n + 9;
    await Task.Delay(0);
    return b.F!();
  end AsyncN;
end KR;
'''

# kind -> (type, -, -, call suffix, by-value Use method, value of the default component)
REC_KINDS = {
    'body': ('B1', None, 'new B1()', '()', 'KR.UseB', 1),
    'pos': ('P1', 'new P1(lambda() => 1)', 'new P1(lambda() => 1)', '()', 'KR.UseP', 1),
    'nul': ('N1', None, None, '!()', 'KR.UseN', None),
}


def _rec_new(kind):
    """Lines declaring `b` as a fresh record of the kind whose component returns 1."""
    if kind == 'body':
        return ['var b := new B1();']
    if kind == 'pos':
        return ['var b := new P1(lambda() => 1);']
    return ['var b := new N1();', 'b.F := lambda() => 1;']


# Each shape: (name, kinds, builder(kind) -> lines, U(i) -> int, doc).
# Every builder declares `gl := lambda() => n + 9;` (captures the step's int)
# where it needs a second value; n = i.  Values are hand-derived per shape.
def _c(kind):
    return REC_KINDS[kind][3]


def _shape_local_called(k):
    return _rec_new(k) + ['acc := acc + b.F%s;' % _c(k)]


def _shape_store_called(k):
    return _rec_new(k) + ['var gl := lambda() => n + 9;', 'b.F := gl;', 'acc := acc + b.F%s;' % _c(k)]


def _shape_store_twice_called(k):
    return _rec_new(k) + ['var gl := lambda() => n + 9;', 'b.F := gl;', 'b.F := lambda() => 4;',
                          'acc := acc + b.F%s;' % _c(k)]


def _shape_captured_then_store(k):
    return _rec_new(k) + ['var gl := lambda() => n + 9;', 'var kk := lambda() => b.F%s;' % _c(k),
                          'b.F := gl;', 'acc := acc + kk() + b.F%s;' % _c(k)]


def _shape_store_in_lambda(k):
    return _rec_new(k) + ['var kk := lambda() => do', '  b.F := lambda() => n + 9;',
                          '  return b.F%s;' % _c(k), 'end;', 'acc := acc + kk();']


def _shape_store_self(k):
    return _rec_new(k) + ['var c := b;', 'c.F := lambda() => n + 9;', 'b.F := c.F;',
                          'acc := acc + b.F%s + c.F%s;' % (_c(k), _c(k))]


def _shape_nested_store(k):
    return ['var o := new O1(new B1());', 'var gl := lambda() => n + 9;',
            'var inner := o.Inner;', 'inner.F := gl;', 'acc := acc + inner.F() + o.Inner.F();']


def _shape_field_record_store(k):
    return ['var h := new RH();', 'var gl := lambda() => n + 9;', 'h.R.F := gl;',
            'acc := acc + h.R.F();']


def _shape_ref_param_store(k):
    m = 'KR.MutB' if k == 'body' else 'KR.MutN'
    return _rec_new(k) + ['acc := acc + b.F%s;' % _c(k), '%s(ref b);' % m,
                          'acc := acc + b.F%s;' % _c(k)]


def _shape_ref_component(k):
    m = 'KR.SetF' if k == 'body' else 'KR.SetFN'
    return _rec_new(k) + ['%s(ref b.F, n);' % m, 'acc := acc + b.F%s;' % _c(k)]


def _shape_with_after_store(k):
    return _rec_new(k) + ['var gl := lambda() => n + 9;', 'b.F := gl;',
                          'var c := b with(F := lambda() => 4);',
                          'acc := acc + b.F%s + c.F%s;' % (_c(k), _c(k))]


def _shape_with_copy(k):
    return _rec_new(k) + ['var c := b with(F := lambda() => n + 9);',
                          'acc := acc + b.F%s + c.F%s;' % (_c(k), _c(k))]


def _shape_component_read(k):
    return _rec_new(k) + ['var g := b.F%s;' % ('' if k != 'nul' else '!'), 'acc := acc + g();']


def _shape_component_to_array(k):
    return _rec_new(k) + ['var fs := new Array<() -> int>();',
                          'fs.Add(b.F%s);' % ('' if k != 'nul' else '!'), 'acc := acc + fs[0]();']


def _shape_assign_copy(k):
    return _rec_new(k) + ['var c := b;', 'c := b;', 'acc := acc + c.F%s;' % _c(k)]


def _shape_declare_then_assign_store(k):
    t = REC_KINDS[k][0]
    return _rec_new(k) + ['var c: %s;' % t, 'c := b;', 'c.F := lambda() => n + 9;',
                          'acc := acc + b.F%s + c.F%s;' % (_c(k), _c(k))]


def _shape_byvalue_arg(k):
    return _rec_new(k) + ['acc := acc + %s(b);' % REC_KINDS[k][4]]


def _shape_byvalue_then_store(k):
    return _rec_new(k) + ['acc := acc + %s(b);' % REC_KINDS[k][4], 'b.F := lambda() => n + 9;',
                          'acc := acc + b.F%s;' % _c(k)]


def _shape_if_expr_copy(k):
    return _rec_new(k) + ['var c := (if n mod 2 = 0 then b else b);', 'acc := acc + c.F%s;' % _c(k)]


def _shape_method_ref(k):
    return _rec_new(k) + ['var m := b.Get;', 'b.F := lambda() => n + 9;',
                          'acc := acc + m() + b.F%s;' % _c(k)]


def _shape_nullable_typed_copy(k):
    t = REC_KINDS[k][0]
    return _rec_new(k) + ['var c: %s? := b;' % t, 'b.F := lambda() => n + 9;',
                          'acc := acc + c!.F%s + b.F%s;' % (_c(k), _c(k))]


def _shape_case_binding(k):
    return _rec_new(k) + ['var r := (case b of var x => x.Get());',
                          'b.F := lambda() => n + 9;', 'acc := acc + r + b.F%s;' % _c(k)]


def _shape_temp_arg(k):
    if k == 'body':
        return ['acc := acc + KR.UseB(new B1());']
    return ['acc := acc + KR.UseP(new P1(lambda() => n + 9));']


def _shape_temp_arg_generic(k):
    if k == 'body':
        return ['acc := acc + KR.TakeG<B1>(new B1());']
    return ['acc := acc + KR.TakeG<P1>(new P1(lambda() => n + 9));']


def _shape_temp_called(k):
    if k == 'body':
        return ['acc := acc + new B1().F();']
    return ['acc := acc + new P1(lambda() => n + 9).F();']


def _shape_fn_from_temp(k):
    if k == 'body':
        return ['var f := new B1().F;', 'acc := acc + f();']
    return ['var f := new P1(lambda() => n + 9).F;', 'acc := acc + f();']


def _shape_temp_method_call(k):
    if k == 'body':
        return ['acc := acc + new B1().Get();']
    return ['acc := acc + new P1(lambda() => n + 9).Get();']


def _shape_with_on_temp(k):
    if k == 'body':
        return ['var c := new B1() with(F := lambda() => n + 9);', 'acc := acc + c.F();']
    return ['var c := new P1(lambda() => 1) with(F := lambda() => n + 9);', 'acc := acc + c.F();']


def _shape_lambda_arg_temp(k):
    return ['var gl := lambda() => n + 9;', 'acc := acc + KR.UseP(new P1(gl));']


def _bn(k, b, n):
    return (b if k == 'body' else n)


def _shape_async_frame(k):
    return ['acc := acc + await KR.%s(n);' % _bn(k, 'AsyncB', 'AsyncN')]


def _shape_iterator_frame(k):
    return ['for var x in KR.%s(n) do' % _bn(k, 'FrameB', 'FrameN'), '  acc := acc + x;', 'end;']


def _shape_iterator_arg_then_store(k):
    return _rec_new(k) + ['var it := KR.%s(b);' % _bn(k, 'GenB', 'GenN'),
                          'b.F := lambda() => n + 9;',
                          'for var x in it do', '  acc := acc + x;', 'end;',
                          'acc := acc + b.F%s;' % _c(k)]


def _shape_iterator_ref_component(k):
    return ['for var x in KR.%s(n) do' % _bn(k, 'RefFrameB', 'RefFrameN'), '  acc := acc + x;', 'end;']


def _shape_byvalue_then_ref_component(k):
    return _rec_new(k) + ['acc := acc + %s(b);' % REC_KINDS[k][4],
                          '%s(ref b.F, n);' % _bn(k, 'KR.SetF', 'KR.SetFN'),
                          'acc := acc + b.F%s;' % _c(k)]


def _shape_ref_forward_component(k):
    return _rec_new(k) + ['%s(ref b, n);' % _bn(k, 'KR.FwdB', 'KR.FwdN'), 'acc := acc + b.F%s;' % _c(k)]


def _shape_lambda_ref_component(k):
    return _rec_new(k) + ['var kk := lambda() => do',
                          '  %s(ref b.F, n);' % _bn(k, 'KR.SetF', 'KR.SetFN'),
                          '  return b.F%s;' % _c(k), 'end;', 'acc := acc + kk() + b.F%s;' % _c(k)]


def _shape_call_result_ref_component(k):
    return ['var c := KR.%s();' % _bn(k, 'BuildB', 'BuildN'),
            '%s(ref c.F, n);' % _bn(k, 'KR.SetF', 'KR.SetFN'), 'acc := acc + c.F%s;' % _c(k)]


def _shape_object_typed_copy(k):
    t = REC_KINDS[k][0]
    return _rec_new(k) + ['var o: Object := b;', 'b.F := lambda() => n + 9;',
                          'acc := acc + (o as %s)!.F%s + b.F%s;' % (t, _c(k), _c(k))]


# shapes whose Step must be `async` (it awaits)
REC_ASYNC = ('async_frame',)


def _v9(i):
    return i + 9


# name, kinds, builder, U(i, kind), doc
REC_SHAPES = [
    ('local_called', ('body', 'pos', 'nul'), _shape_local_called, lambda i, k: 1,
     'a fresh record, its component called'),
    ('store_called', ('body', 'nul'), _shape_store_called, lambda i, k: _v9(i),
     'a capture-bearing-free local lambda stored into the component, then called'),
    ('store_twice_called', ('body', 'nul'), _shape_store_twice_called, lambda i, k: 4,
     'the component stored twice (the first store is given back), then called'),
    ('captured_then_store', ('body', 'nul'), _shape_captured_then_store,
     lambda i, k: 2 * _v9(i),
     'the record captured by a lambda formed BEFORE a store to its component'),
    ('store_in_lambda', ('body', 'nul'), _shape_store_in_lambda, lambda i, k: _v9(i),
     'the store to the component made inside a lambda that captures the record'),
    ('store_self', ('body', 'nul'), _shape_store_self, lambda i, k: 2 * _v9(i),
     'a component stored from another record copy\'s component (b.F := c.F)'),
    ('nested_store', ('body',), _shape_nested_store, lambda i, k: _v9(i) + 1,
     'a store through a copy of a nested record component (o.Inner)'),
    ('field_record_store', ('body',), _shape_field_record_store, lambda i, k: _v9(i),
     'a store through a class field of record type (h.R.F := gl)'),
    ('ref_param_store', ('body', 'nul'), _shape_ref_param_store, lambda i, k: 1 + 5,
     'the record passed by `ref`; the callee stores its own local lambda into the component'),
    ('ref_component', ('body', 'nul'), _shape_ref_component, lambda i, k: i,
     'the component itself passed by `ref`; the callee stores a lambda capturing its parameter'),
    ('with_after_store', ('body', 'nul'), _shape_with_after_store, lambda i, k: _v9(i) + 4,
     'a `with` copy taken after a store to the component'),
    ('with_copy', ('body', 'pos', 'nul'), _shape_with_copy, lambda i, k: 1 + _v9(i),
     'a `with` copy replacing the component'),
    ('component_read', ('body', 'pos', 'nul'), _shape_component_read, lambda i, k: 1,
     'the component read out as a value (var g := b.F)'),
    ('component_to_array', ('body', 'pos', 'nul'), _shape_component_to_array, lambda i, k: 1,
     'the component read into a collection (fs.Add(b.F))'),
    ('assign_copy', ('body', 'pos', 'nul'), _shape_assign_copy, lambda i, k: 1,
     'a whole-record assignment copy (c := b)'),
    ('declare_then_assign_store', ('body', 'nul'), _shape_declare_then_assign_store,
     lambda i, k: 1 + _v9(i),
     'a declared-then-assigned copy, then a store into the copy'),
    ('byvalue_arg', ('body', 'pos', 'nul'), _shape_byvalue_arg, lambda i, k: 1,
     'the record passed by value; the callee calls the component'),
    ('byvalue_then_store', ('body', 'nul'), _shape_byvalue_then_store, lambda i, k: 1 + _v9(i),
     'passed by value, then a store into the caller\'s record'),
    ('if_expr_copy', ('body', 'pos', 'nul'), _shape_if_expr_copy, lambda i, k: 1,
     'an if-expression copy of the record'),
    ('method_ref', ('body', 'nul'), _shape_method_ref, lambda i, k: 1 + _v9(i),
     'a method reference over the record (copied receiver) formed before a store'),
    ('nullable_typed_copy', ('body', 'nul'), _shape_nullable_typed_copy, lambda i, k: 1 + _v9(i),
     'a copy at the record\'s nullable type beside a store'),
    ('case_binding', ('body', 'nul'), _shape_case_binding, lambda i, k: 1 + _v9(i),
     'a `case` binding of the record beside a store'),
    ('temp_arg', ('body', 'pos'), _shape_temp_arg, lambda i, k: 1 if k == 'body' else _v9(i),
     'a record temporary passed by value'),
    ('temp_arg_generic', ('body', 'pos'), _shape_temp_arg_generic, lambda i, k: 1,
     'a record temporary passed to a generic method'),
    ('temp_called', ('body', 'pos'), _shape_temp_called, lambda i, k: 1 if k == 'body' else _v9(i),
     'the component of a record temporary called'),
    ('fn_from_temp', ('body', 'pos'), _shape_fn_from_temp, lambda i, k: 1 if k == 'body' else _v9(i),
     'the component read out of a record temporary into a local'),
    ('temp_method_call', ('body', 'pos'), _shape_temp_method_call,
     lambda i, k: 1 if k == 'body' else _v9(i),
     'a method of a record temporary that calls its own component (#10473)'),
    ('with_on_temp', ('body', 'pos'), _shape_with_on_temp, lambda i, k: _v9(i),
     '`with` over a record temporary'),
    ('lambda_arg_temp', ('pos',), _shape_lambda_arg_temp, lambda i, k: _v9(i),
     'a positional record temporary built from a local lambda, passed by value'),
    ('async_frame', ('body', 'nul'), _shape_async_frame, lambda i, k: _v9(i),
     'a record local of an async method, stored across `await`'),
    ('iterator_frame', ('body', 'nul'), _shape_iterator_frame, lambda i, k: 1 + _v9(i),
     'a record local of an iterator, stored across `yield return`'),
    ('iterator_arg_then_store', ('body', 'nul'), _shape_iterator_arg_then_store,
     lambda i, k: 1 + _v9(i),
     'the record passed to an iterator (copied into its frame), then a store, then iterated'),
    ('iterator_ref_component', ('body', 'nul'), _shape_iterator_ref_component, lambda i, k: i,
     'an iterator local\'s component passed by `ref` and stored by the callee'),
    ('byvalue_then_ref_component', ('body', 'nul'), _shape_byvalue_then_ref_component,
     lambda i, k: 1 + i,
     'passed by value, then its component passed by `ref` and stored by the callee'),
    ('ref_forward_component', ('body', 'nul'), _shape_ref_forward_component, lambda i, k: i,
     'the record passed by `ref`; the callee forwards `ref r.F` to a storing callee'),
    ('lambda_ref_component', ('body', 'nul'), _shape_lambda_ref_component, lambda i, k: 2 * i,
     'a lambda capturing the record passes `ref b.F` to a storing callee'),
    ('call_result_ref_component', ('body', 'nul'), _shape_call_result_ref_component, lambda i, k: i,
     'a record returned by a call, its component then passed by `ref` and stored'),
    ('object_typed_copy', ('body', 'nul'), _shape_object_typed_copy, lambda i, k: 1 + _v9(i),
     'a copy boxed at `Object` beside a store'),
]

REC_FLOWS = [
    ('loop', lambda b: b, lambda u, i: u),  # the 200x loop only (the shapes' own flow)
    ('try_after', _flow_try_after, lambda u, i: u + (1000 if i % 3 == 0 else 0)),
]


def _rec_program(body, is_async=False):
    a, t, w = ('async ', 'Task<int>', 'await ') if is_async else ('', 'int', '')
    out = [REC_PRELUDE,
           'class Prog',
           '  public static %smethod Step(i: int): %s' % (a, t),
           '    var acc := 0;',
           '    var n := i;']
    out += _ind(body, 2)
    out += ['    return acc;',
            '  end Step;',
            '  public static %smethod Main(): %s' % (a, t),
            '    var total := 0;',
            '    for var i in 0..<%d do' % ITER,
            '      total := total + %sProg.Step(i);' % w,
            '    end;',
            '    Console.WriteLine(total);',
            '    return 0;',
            '  end Main;',
            'end Prog;', '']
    return '\n'.join(out)


def fnrec_cells():
    for sname, kinds, builder, uf, _doc in REC_SHAPES:
        for kind in ('body', 'pos', 'nul'):
            for fname, fwrap, fval in REC_FLOWS:
                name = 'fr__%s__%s__%s' % (sname, kind, fname)
                axes = {'family': 'fnrec', 'value_kind': 'record-fn-component', 'producer': kind,
                        'position': sname, 'flow': fname}
                if kind not in kinds:
                    if kind == 'pos' and sname not in ('nested_store', 'field_record_store'):
                        why = ('illegal: §9.4 (v0.361) properties generated from positional fields '
                               'are read-only: no store to the component, by assignment or through `ref`')
                    elif kind == 'pos' and sname in ('async_frame', 'iterator_frame', 'iterator_ref_component',
                                                     'call_result_ref_component'):
                        why = ('illegal: §9.4 (v0.361) properties generated from positional fields '
                               'are read-only: the shape stores into the component')
                    elif kind == 'nul' and sname.startswith(('temp', 'fn_from', 'with_on', 'lambda_arg')):
                        why = ('n/a: the nullable record kind is default-constructed with a null '
                               'component, so a temporary of it has nothing to call')
                    else:
                        why = 'n/a: the shape is written over the body record only'
                    yield name, axes, None, None, why
                    continue
                prog = _rec_program(fwrap(builder(kind)), sname in REC_ASYNC)
                total = sum(fval(uf(i, kind), i) for i in range(ITER))
                yield name, axes, prog, str(total), None


# --------------------------------------------------------------------------
# seed: rev-c-m07's unwind seeds, generalised.  value kind x argument form x
# raise site.  Every iteration raises, so every step adds 1000 (`caught`).
# --------------------------------------------------------------------------
SEED_PRELUDE = '''module OS;

record Rec(Name: string);

class Cell
  public val: int;
  public constructor(v: int)
    val := v;
  end constructor;
end Cell;

choice Own
  Held(owned r: Cell),
  Empty;
end Own;

class KS
  public static method Thr(): int
    throw new Exception("arg");
  end Thr;
  public static method TakeRec(p: Rec)
    throw new Exception("boom");
  end TakeRec;
  public static method TakeRec2(p: Rec, n: int)
  end TakeRec2;
  public static method TakeOwn(owned p: Own)
    throw new Exception("boom");
  end TakeOwn;
  public static method TakeOwn2(owned p: Own, n: int)
  end TakeOwn2;
  public static method TakeCell(owned p: Cell)
    throw new Exception("boom");
  end TakeCell;
  public static method TakeCell2(owned p: Cell, n: int)
  end TakeCell2;
  public static method TakeFn(f: () -> int)
    throw new Exception("boom");
  end TakeFn;
  public static method TakeFn2(f: () -> int, n: int)
  end TakeFn2;
  public static method TakeStr(p: string)
    throw new Exception("boom");
  end TakeStr;
  public static method TakeStr2(p: string, n: int)
  end TakeStr2;
end KS;
'''

# kind -> (inline expr, local decl, local use, method stem)
SEED_KINDS = [
    ('record', '(new Rec($"r{i}"))', 'var a := new Rec($"r{i}");', 'a', 'TakeRec'),
    ('choice', '(Own.Held(new Cell(i)))', 'var a := Own.Held(new Cell(i));', 'a', 'TakeOwn'),
    ('class', '(new Cell(i))', 'var a := new Cell(i);', 'move a', 'TakeCell'),
    ('fn', '(lambda() => i + t.Length)', 'var a := lambda() => i + t.Length;', 'a', 'TakeFn'),
    ('string', '($"s{i}")', 'var a := $"s{i}";', 'a', 'TakeStr'),
]


def seed_cells():
    for kname, inline, decl, use, stem in SEED_KINDS:
        for form in ('inline', 'local'):
            for raise_site in ('callee_raises', 'later_arg_raises'):
                name = 'sd__%s__%s__%s' % (kname, form, raise_site)
                axes = {'family': 'seed', 'value_kind': kname, 'producer': form,
                        'position': 'by_value_arg', 'flow': raise_site}
                arg = inline[1:-1] if form == 'inline' else use
                pre = [] if form == 'inline' else [decl]
                if raise_site == 'callee_raises':
                    call = 'KS.%s(%s);' % (stem, arg)
                else:
                    call = 'KS.%s2(%s, KS.Thr());' % (stem, arg)
                body = ['var t := $"t{i}";'] + pre + ['try', '  ' + call,
                                                      'catch', '  Exception => caught := caught + 1;',
                                                      'end;']
                prog = (SEED_PRELUDE + '\nclass Prog\n  public static method Main(): int\n'
                        '    var caught := 0;\n'
                        '    for var i in 0..<%d do\n' % ITER
                        + '\n'.join(_ind(body, 3)) + '\n'
                        '    end;\n'
                        '    Console.WriteLine(caught);\n'
                        '    return 0;\n'
                        '  end Main;\n'
                        'end Prog;\n')
                yield name, axes, prog, str(ITER), None


FAMILIES = [('fnval', fnval_cells), ('fnrec', fnrec_cells), ('seed', seed_cells)]
AXES = ('family', 'value_kind', 'producer', 'position', 'flow')


def all_cells(families=None):
    for fam, fn in FAMILIES:
        if families and fam not in families:
            continue
        for c in fn():
            yield c


# Every row of /var/tmp/bezel-scratch/r47-c-fnrec/shapes.tsv (its `probe`
# column), mapped to the generated cell that reproduces its shape.
SHAPES_COVERAGE = [
    ('ff1_w06_store_then_captured', 'fr__captured_then_store__body__loop'),
    ('rff1_z19_store_in_lambda_body', 'fr__store_in_lambda__body__loop'),
    ('ff1_w07_nullable_fn_field', 'fr__store_twice_called__nul__loop'),
    ('ff1_w13_nullable_fn_field_called', 'fr__store_twice_called__nul__loop'),
    ('ff1_w14_init_called_then_captured', 'fr__captured_then_store__body__loop'),
    ('ff1_w18_store_self_component', 'fr__store_self__body__loop'),
    ('rff1_z06_nested_positional_store_local', 'fr__nested_store__body__loop'),
    ('rff1_z06b_nested_body_store_local', 'fr__field_record_store__body__loop'),
    ('rff1_z12b_ref_param_store_local', 'fr__ref_param_store__body__loop'),
    ('rff1_z21_with_after_store', 'fr__with_after_store__body__loop'),
    ('ff2_u20_with_copy_then_store', 'fr__with_copy__body__loop'),
    ('ff2_y07_copy_component_read', 'fr__component_read__body__loop'),
    ('ff2_y08_copy_escapes_array', 'fr__component_to_array__body__loop'),
    ('d10_local_read_value', 'fr__component_read__body__loop'),
    ('ff2_v08_copy_by_assignment', 'fr__assign_copy__body__loop'),
    ('ff2_u07_declare_then_assign_copy_store', 'fr__declare_then_assign_store__body__loop'),
    ('ff2_y21_byvalue_arg_and_copy', 'fr__byvalue_arg__body__loop'),
    ('ff2_v06_iterator_arg_then_store', 'fr__iterator_arg_then_store__body__loop'),
    ('ff2_v11_if_expr_copy', 'fr__if_expr_copy__body__loop'),
    ('ff2_v01_method_ref_before_store', 'fr__method_ref__body__loop'),
    ('ff2_y26_nullable_typed_copy', 'fr__nullable_typed_copy__body__loop'),
    ('ff2_y27_object_typed_copy', 'fr__object_typed_copy__body__loop'),
    ('ff2_v03c_pattern_binding_b1', 'fr__case_binding__body__loop'),
    ('ff2_v14_case_expr_binding_then_store', 'fr__case_binding__body__loop'),
    ('ff2_u21_async_copy_across_await', 'fr__async_frame__body__loop'),
    ('ff2_u22_iterator_copy_across_yield', 'fr__iterator_frame__body__loop'),
    ('rff3_g_g15_temporary_argument_non_generic', 'fr__temp_arg__body__loop'),
    ('rff3_g_g12_temporary_argument', 'fr__temp_arg_generic__body__loop'),
    ('rff3_t_t02_temp_arg', 'fr__temp_arg__pos__loop'),
    ('rff3_t_t03_temp_arg_generic', 'fr__temp_arg_generic__pos__loop'),
    ('d04b_pos_temp_lambda', 'fr__temp_arg__pos__loop'),
    ('d04_pos_temp_local_lambda', 'fr__lambda_arg_temp__pos__loop'),
    ('rff3_t_t01_temp_called', 'fr__temp_called__body__loop'),
    ('rff3_g_g16_temporary_called', 'fr__temp_called__body__loop'),
    ('rff3_t_t07_fn_from_temp', 'fr__fn_from_temp__body__loop'),
    ('rff3_t_t08_nested_temp', 'fr__temp_called__pos__loop'),
    ('rff3_t_t10_prop_temp', 'fr__temp_method_call__body__loop'),
    ('rff3_t_t14_with_on_temp', 'fr__with_on_temp__body__loop'),
    ('d15_temp_discard', 'fr__temp_called__body__loop'),
    ('i10473_repro', 'fr__temp_method_call__pos__loop'),
    ('d06_10473_get', 'fr__temp_method_call__pos__loop'),
    ('hBcells_b15_param_source', 'fr__byvalue_then_store__body__loop'),
    ('hBcells_ff1_z20_passed_by_value_then_store', 'fr__byvalue_then_store__body__loop'),
    ('d08_local_byvalue_usef', 'fr__byvalue_arg__body__loop'),
    ('hBcells_ff1_z19_store_in_lambda_body', 'fr__store_in_lambda__body__loop'),
    ('hBcells_ff1_t06_w06_twin_read_first', 'fr__captured_then_store__body__loop'),
    ('hBcells_ff1_t39_z19_twin_read_first', 'fr__store_in_lambda__nul__loop'),
    ('hBcells_ff1_z21_with_after_store', 'fr__with_after_store__body__loop'),
    ('hBcells_ff1_t41_z21_twin_read_first', 'fr__with_after_store__nul__loop'),
    ('hBcells_ff1_z12b_ref_param_store_local', 'fr__ref_param_store__body__loop'),
    ('hBcells_ff1_t32b_z12b_twin_read_first', 'fr__ref_param_store__nul__loop'),
    ('hBcells_one_escret_writes', 'fr__call_result_ref_component__body__loop'),
    ('m_two_escret_writes', 'fr__call_result_ref_component__body__try_after'),
    ('hBbs_p1_captured_record_lambda_ref_write', 'fr__lambda_ref_component__body__loop'),
    ('hBbs_p3_ref_record_formal_forward', 'fr__ref_forward_component__body__loop'),
    ('hBbs_p4_declined_local_ref_write', 'fr__byvalue_then_ref_component__body__loop'),
    ('hBbs_p7_iterator_local_ref_write', 'fr__iterator_ref_component__body__loop'),
]


def write(out, families=None):
    cells_dir = os.path.join(out, 'cells')
    os.makedirs(cells_dir, exist_ok=True)
    illegal_dir = os.path.join(out, 'illegal')
    os.makedirs(illegal_dir, exist_ok=True)
    man, pruned, illegal = [], [], []
    names = []
    for name, axes, prog, expected, reason in all_cells(families):
        names.append(name)
        row = [name] + [axes[a] for a in AXES]
        if reason is not None:
            pruned.append(row + [reason])
            if prog is not None:
                rel = 'illegal/%s.bzl' % name
                with open(os.path.join(out, rel), 'w', encoding='utf-8', newline='\n') as f:
                    f.write(prog)
                illegal.append(row + ['reject', rel])
            continue
        rel = 'cells/%s.bzl' % name
        with open(os.path.join(out, rel), 'w', encoding='utf-8', newline='\n') as f:
            f.write(prog)
        man.append(row + [expected, rel])
    if len(set(names)) != len(names):
        raise SystemExit('gen.py: duplicate cell names')
    with open(os.path.join(out, 'manifest.tsv'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\t'.join(('cell',) + AXES + ('expected', 'program')) + '\n')
        for r in man:
            f.write('\t'.join(r) + '\n')
    with open(os.path.join(out, 'pruned.tsv'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\t'.join(('cell',) + AXES + ('reason',)) + '\n')
        for r in pruned:
            f.write('\t'.join(r) + '\n')
    # The illegal cells that have a program: run.py --illegal compiles each and
    # expects a rejection (an acceptance is a silent-acceptance defect).
    with open(os.path.join(out, 'illegal.tsv'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\t'.join(('cell',) + AXES + ('expected', 'program')) + '\n')
        for r in illegal:
            f.write('\t'.join(r) + '\n')
    return len(man), len(pruned)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--out', help='output directory')
    ap.add_argument('--family', action='append', choices=[f for f, _ in FAMILIES])
    ap.add_argument('--list', action='store_true', help='print the legal cell names and exit')
    a = ap.parse_args(argv)
    if a.list:
        for name, _axes, _prog, _e, reason in all_cells(a.family):
            if reason is None:
                print(name)
        return 0
    if not a.out:
        ap.error('--out is required')
    n, p = write(a.out, a.family)
    print('gen.py: %d cells, %d pruned -> %s' % (n, p, a.out))
    return 0


if __name__ == '__main__':
    sys.exit(main())
