// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10526 (§11.2, Appendix A.4, v0.361) — an INTERFACE INDEXER's accessor
// may carry a BODY, and it is SILENTLY IGNORED.
//
// §11.2 (spec line 2009): "Interface members are implicitly public, have no
// body, and end with `;`." Appendix A.4's `IfaceIndexer` commentary (spec
// lines 11975-11983) says the accessor-block form uses "the `;`-terminated
// AccessorBody (no implementation), enforced semantically"; §23.4 (spec line
// 5887): "Indexers may be declared in interfaces with the body-less form."
//
// The program below is issue #10526's repro (3) VERBATIM. MEASURED on the
// base (`r30-c1` @ `a8828fafb`): `bezelc -c` reported ZERO diagnostics and
// exited 0 — the indexer's own `get => 1;` parsed and was then dropped.
//
// The report points at the accessor's own BODY (the `=>`'s right-hand side).

module M;
public interface I
  property [x: int]: int get => 1;
  // CHECK: :[[@LINE-1]]:33: interface indexer may not have a body — the accessor body would be silently ignored (§11.2)
  end;
end I;
