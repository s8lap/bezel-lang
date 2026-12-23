module Lib;
import System;
import System.Collections.Generic;
import System.Serialization;
import System.Threading;
import System.Interop;
public record DayOfWeekX(A: int);
public class H
  public static method Param(): Object
    return lambda(d: DayOfWeek) => 7;
  end Param;
  public static method Result(): Object
    var f: () -> DayOfWeek := lambda() => DayOfWeek.Friday;
    return f;
  end Result;
  public static method Kind(): Object
    return lambda(d: DateTimeKind) => 8;
  end Kind;
  public static method G(): Object
    return lambda(d: Guid, t: DateTime?) => 9;
  end G;
  public static method Rg(): Object
    return lambda(d: Range<int>) => 9;
  end Rg;
  public static method Cmp(): Object
    return lambda(d: IComparable<int>) => 9;
  end Cmp;
  public static method IsParam(o: Object): bool => o is (DayOfWeek) -> int;
  public static method IsInt(o: Object): bool => o is (int) -> int;
  public static method IsG(o: Object): bool => o is (Guid, DateTime?) -> int;
  public static method CallParam(o: Object): int
    var f := o as ((DayOfWeek) -> int);
    if f <> null then return f(DayOfWeek.Monday); end;
    return -1;
  end CallParam;
  public static method Mk(): (Guid, DateTime?) -> int => lambda(d, t) => 9;
end H;
