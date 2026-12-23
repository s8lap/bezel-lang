//! case: s2_8_3_9986
//! doc: spec
//! section: 2.8.3
//! title: function types naming prelude types are one identity across modules in is and as
//! rule: match identically regardless of which artifact produced the value or performs the test
//! cites: 2.8.3, 12.7
//! expect: run
//! output: True\nFalse\nFalse\nTrue\nTrue\nFalse\nTrue\nFalse\nTrue\nTrue\n--\nTrue\nFalse\n5\nTrue\nTrue\nTrue\n7
//! issue: 10915
//! notes: Harvested by R49 harvest4 from rv-10917. Trace: each test compares the same parameter and result types; only DayOfWeek?, int and a non-nullable DateTime differ from the boxed type, and Kind takes DateTimeKind.
module Conf;
import System;
import System.Collections.Generic;
import System.Serialization;
import System.Threading;
import System.Interop;
import Lib;
public class C
  public static method Main(): int
    Console.WriteLine(Lib.H.Param() is (DayOfWeek) -> int);
    Console.WriteLine(Lib.H.Param() is (int) -> int);
    Console.WriteLine(Lib.H.Param() is (DayOfWeek?) -> int);
    Console.WriteLine(Lib.H.Result() is () -> DayOfWeek);
    Console.WriteLine(Lib.H.Kind() is (DateTimeKind) -> int);
    Console.WriteLine(Lib.H.Kind() is (DayOfWeek) -> int);
    Console.WriteLine(Lib.H.G() is (Guid, DateTime?) -> int);
    Console.WriteLine(Lib.H.G() is (Guid, DateTime) -> int);
    Console.WriteLine(Lib.H.Rg() is (Range<int>) -> int);
    Console.WriteLine(Lib.H.Cmp() is (IComparable<int>) -> int);
    Console.WriteLine("--");
    var l: (DayOfWeek) -> int := lambda(d) => 5;
    Console.WriteLine(Lib.H.IsParam(l));
    Console.WriteLine(Lib.H.IsInt(l));
    Console.WriteLine(Lib.H.CallParam(l));
    var gg: (Guid, DateTime?) -> int := lambda(a, b) => 5;
    Console.WriteLine(Lib.H.IsG(gg));
    var o: Object := Lib.H.Mk();
    Console.WriteLine(o is (Guid, DateTime?) -> int);
    Console.WriteLine(Lib.H.IsG(o));
    var a := Lib.H.Param() as ((DayOfWeek) -> int);
    if a <> null then Console.WriteLine(a(DayOfWeek.Monday)); else Console.WriteLine("null"); end;
    return 0;
  end Main;
end C;
