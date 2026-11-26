// milestone step 1 (spec-derived tests first), #3302 (F2): the widened
// terminal-accessor provenance warning (adopt-then-yield), proposal 0112.
// Spec: language spec §29.11 "Multiple enumeration" (terminal-accessor
// provenance warning), §29.2 "Iterator yield ownership" (enumerator-owned
// yields, adopting arm), v0.360.
//
// EXPECTED RED until the warning exists in the compiler (the whole warning is
// unimplemented at r30-c1, #8496; this row additionally needs the widened,
// adopting arm of the predicate). The warning text is not fixed by the spec;
// the row asserts the source LINE of the call, the word `warning`, and the
// `§29.11` citation every diagnostic of this section carries.
//
// §29.11's own example: an accessor over a minting same-unit iterator warns,
// the concrete collection root and the borrowing `for` remedy stay silent.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=CERTAIN %s
module Conf;

class Probe
  public readonly property Id: int;

  public constructor(id: int)
    Id := id;
  end constructor;

  destructor
    Console.WriteLine($"disposed {Id}");
  end destructor;
end Probe;

public class Program
  public static method Mint(n: int): IEnumerable<Probe>
    var i := 0;
    while i < n do
      yield return new Probe(i);      // a minting yield: the enumerator owns each element
      i++;
    end;
  end Mint;

  public static method Main()
    using var nine := new Probe(9);
    var kept: Array<Probe> := [nine];
    using var probes := Mint(3);
    var p := probes.First();          // warns (§29.11): `First` disposes the element before it returns
    var k := kept.First();            // silent: a concrete collection root
    for var q in Mint(3) do           // the remedy: use each element in the borrowing body
      Console.WriteLine(q.Id);
    end;
  end Main;
end Program;

// CHECK: :46:{{[0-9]+}}:{{ ?warning: ?}}{{.*}}§29.11
// CHECK-NOT: :47:{{[0-9]+}}:{{ ?warning: ?}}{{.*}}§29.11
// CHECK-NOT: :49:{{[0-9]+}}:{{ ?warning: ?}}{{.*}}§29.11
// CERTAIN-NOT: may not survive
