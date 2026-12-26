// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// §35.5 / §9.7: a case-arm payload binding whose scrutinee carries a borrow of a
// PARAMETER. The returned closure that captures `x` carries that source
// (x -> b -> hh -> a), and §9.7 refuses it "whichever sources the record carries,
// a parameter's included" (#11583, #5697; accepted before).

module M; record Holder(S: ArraySpan<int>); choice Box Got(h: Holder), Nothing; end Box; class C public static method Make(a: Array<int>): () -> int var hh := new Holder(a.AsSpan()); var b := Box.Got(hh); case b of Got(var x) => do return lambda(): int => x.S[0]; end, Nothing => do end end; return lambda(): int => 0; end Make; public static method Main(): int var arr := new Array<int>(); arr.Add(7); var f := C.Make(arr); return f(); end Main; end C;

// CHECK: :{{[0-9]+}}:{{[0-9]+}}: returned closure captures `x`, a holder of a borrow of `a`, a plain (borrowing) parameter
