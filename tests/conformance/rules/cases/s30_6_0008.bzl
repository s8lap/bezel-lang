//! case: s30_6_0008
//! doc: spec
//! section: 30.6
//! title: an async lambda for a generic class field (T) -> Task<T> returns the whole record
//! rule: Otherwise a closed target return slot names it
//! cites: 30.1, 14.1
//! expect: run
//! stdout: 5000000000 3
//! issue: 11198
//! notes: issue 11198
module Conf;
import System;
import System.Threading.Tasks;
public record Num(A: long, B: int);
public class R<T>
  public scoped F: (T) -> Task<T>;
  public constructor(scoped f: (T) -> Task<T>) F := f; end constructor;
end R;
public class Program
  public static async method Main(): Task<int>
    using var d := new R<Num>(async lambda(x: Num): Task<Num> => x);
    var ff := d.F;
    var a := await ff(new Num(5000000000L, 3));
    Console.WriteLine($"{a.A} {a.B}");
    return 0;
  end Main;
end Program;
