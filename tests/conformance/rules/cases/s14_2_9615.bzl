//! case: s14_2_9615
//! doc: spec
//! section: 14.2
//! title: a class-level where clause with two instantiations of one interface is read at each
//!   bound
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to
//! cites: 14.2
//! expect: run
//! stdout: ab!,50,3
//! notes: Harvested from rev-m61-ff2 (probe a6_class_level_bounds; #10112, fixed on the shared
//!   build). Class receiver only; the record-receiver probes are held for #10612.
module Conf;
// trace: Box<Impl> with E: IA<int>, IA<string>. Run: _e.Get("ab") = "ab!"; _e.Get(4) = 5, times 10
//   = 50; s.Length = 3. Output "ab!,50,3".
public interface IA<T>  method Get(v: T): T;  end IA;
public class Impl: IA<int>, IA<string>
  public constructor() end constructor;
  public method Get(v: int): int return v + 1; end Get;
  public method Get(v: string): string return v + "!"; end Get;
end Impl;
public class Box<E> where E: IA<int>, IA<string>
  private _e: E;
  public constructor(e: E) _e := e; end constructor;
  public method Run(): string
    var s := _e.Get("ab");
    var n := _e.Get(4);
    return s + "," + (n * 10).ToString() + "," + s.Length.ToString();
  end Run;
end Box;
public class Prog
  public static method Main()
    var last := "";
    for var i in 0..<200 do
      using var a := new Impl();
      var b := new Box<Impl>(a);
      last := b.Run();
    end for;
    Console.WriteLine(last);
  end Main;
end Prog;
