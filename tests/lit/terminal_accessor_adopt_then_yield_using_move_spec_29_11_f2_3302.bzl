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
// §29.2's own warning-free-at-the-producer spelling, `using var l := move
// line; yield return l;`, still draws the warning at a consumer's terminal
// accessor (§29.2: "a consumer's terminal accessor over such an iterator draws
// §29.11's terminal-accessor provenance warning").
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
  public static method Adopt(owned line: Probe): IEnumerable<Probe>
    using var l := move line;
    yield return l;
  end Adopt;

  public static method Main()
    var r := Adopt(new Probe(1)).First();
  end Main;
end Program;

// CHECK: :42:{{[0-9]+}}:{{ ?warning: ?}}{{.*}}§29.11
// CERTAIN-NOT: may not survive
