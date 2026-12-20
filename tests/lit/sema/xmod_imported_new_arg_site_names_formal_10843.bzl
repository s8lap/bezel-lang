// RUN: %bezelc -c -o %t.lib.o %S/xmod_imported_new_arg_site_names_formal_10843__lib.bzl
// RUN: %not %bezelc -c %s --import %t.lib.o 2>&1 | FileCheck %s
//
// Issue #10843 / spec §2.8.2 clause 2, §2.8.3 rule 4, §5.1 (v0.363) — the
// IMPORTED CONSTRUCTOR channel's §5.1 report names the FORMAL PARAMETER,
// exactly as the one-module `new` report does.
//
// §2.8.2 clause 2: "An external instantiation behaves identically to a
// same-module instantiation of the same generic at the same arguments."
// §2.8.3 rule 4: the program types the same way whichever artifact declared
// the type. The two channels reported the SAME refusal in TWO SPELLINGS —
// the imported one named the ARGUMENT's POSITION, the one-module one the
// FORMAL:
//
//   imported (pre-fix): "the `new Box`: argument 1 has a type that is not
//                        implicitly convertible to the target type (§5.1)"
//   one-module:         "the argument `n` to `new Box` has a type that is
//                        not implicitly convertible to the target type (§5.1)"
//
// The `CHECK` block below is therefore the one-module diagnostic verbatim: a
// downstream `grep -F` and a local row's `CHECK` must find ONE needle in
// both legs, so a cross-module rejection is indistinguishable from the local
// one at the same location (the property #3141 pins and #3173 keeps).
//
// THE POSITIVE CHECK IS THE DISCRIMINATOR, and it bites on its own: the
// needle is a CONTIGUOUS substring, and the pre-fix spelling
// ("the `new Box`: argument 1 has a type that is not implicitly
// convertible to the target type (§5.1)") does not contain it — so this row
// is RED on the base and GREEN with the fix. A `CHECK-NOT` for the old
// spelling is deliberately NOT written here: the old text and the new text
// occupy the SAME diagnostic LINE, and a negative directive scans only the
// region BETWEEN its surrounding matches, so it could not see the old text
// where it stood (the #7069 hazard).
//
// The escape guard below — a gtest-style harness maps a compiler CRASH to the
// same signal as a clean reject, so pinning the diagnostic's CONTENT is what
// distinguishes a real §5.1 rejection from an ICE escape. `internal:` is
// codegen-only and cannot occur on a row that rejects in the front end; the
// front end's own ICE marker is `internal compiler error`, and it is printed
// BEFORE any user-facing diagnostic — so the negative directive above the
// positive match is the one that can see it.
module M10843;

import L10843;

public class Program10843
  public static method Main(): int
    var b: Box := new Box("a");
    Console.WriteLine(b);
    return 0;
  end Main;
end Program10843;

// #7069: the front end's ICE marker is printed BEFORE any user-facing
// diagnostic, and a negative directive scans only the region between the
// surrounding matches — so it is written ABOVE the positive match.
// CHECK-NOT: internal compiler error
// CHECK: :{{[0-9]+}}:{{[0-9]+}}: the argument `n` to `new Box` has a type that is not implicitly convertible to the target type (§5.1)
