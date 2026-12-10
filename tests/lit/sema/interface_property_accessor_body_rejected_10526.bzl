// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10526 (§11.2, Appendix A.4, v0.361) — an INTERFACE property's accessor
// may carry a BODY, and it is SILENTLY IGNORED.
//
// §11.2 (spec line 2009): "Interface members are implicitly public, have no
// body, and end with `;`." Appendix A.4's `IfaceProperty` / `IfaceIndexer`
// commentary (spec lines 11975-11983) says the accessor-block form uses "the
// `;`-terminated AccessorBody (no implementation), enforced semantically" —
// so the grammar over-admits and the rule is a SEMANTIC one.
//
// The program below is issue #10526's repro (1) VERBATIM. MEASURED on the
// base (`r30-c1` @ `a8828fafb`): `bezelc -c` reported ZERO diagnostics and
// exited 0 — the interface's own `get => 1;` parsed and was then dropped, so
// a read through the interface returned the IMPLEMENTING type's value.
//
// The report points at the accessor's own BODY (the `=>`'s right-hand side),
// not at the whole member.

module M;
public interface I
  property P: int get => 1;
  // CHECK: :[[@LINE-1]]:26: interface property `P` may not have a body — the accessor body would be silently ignored (§11.2)
  end P;
end I;
public class C: I
  public property P: int;
end C;
