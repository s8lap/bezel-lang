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
// The no-selector aggregations Min()/Max() and MinOrNull()/MaxOrNull() are
// class-element terminal accessors: each warns over an adopt-then-yield
// iterator.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=CERTAIN %s
module Conf;

class Ranked: IComparable<Ranked>
  public readonly property Id: int;

  public constructor(id: int)
    Id := id;
  end constructor;

  public method CompareTo(other: Ranked): int => Id - other.Id;

  destructor
    Console.WriteLine($"disposed {Id}");
  end destructor;
end Ranked;

public class Program
  public static method Hold(n: int): IEnumerable<Ranked>
    var i := 0;
    while i < n do
      using var p := new Ranked(i);
      yield return p;
      i++;
    end;
  end Hold;

  public static method Main()
    var a := Hold(3).Min();
    var b := Hold(3).Max();
    var c := Hold(3).MinOrNull();
    var d := Hold(3).MaxOrNull();
  end Main;
end Program;

// CHECK: :47:{{[0-9]+}}:{{ ?warning: ?}}{{.*}}§29.11
// CHECK: :48:{{[0-9]+}}:{{ ?warning: ?}}{{.*}}§29.11
// CHECK: :49:{{[0-9]+}}:{{ ?warning: ?}}{{.*}}§29.11
// CHECK: :50:{{[0-9]+}}:{{ ?warning: ?}}{{.*}}§29.11
// CERTAIN-NOT: may not survive
