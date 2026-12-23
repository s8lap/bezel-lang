//! case: s11_1_7207
//! doc: spec
//! section: 11.1
//! title: an override in a generic base with two interface instantiations fills one obligation
//! rule: So the class is well-formed exactly when one member set satisfies every
//!   obligation
//! cites: 12.1, 14.1
//! expect: run
//! stdout: 3 1 2 4 3 1 2 4
//! issue: 11096
//! notes: rv-10932 probes/v01_genbase_two
module Conf;
import System;
import System.Collections;
import System.Collections.Generic;
public interface IC<T>
  method Put(x: T): int;
end IC;
public class B<T>: IC<T>, IC<string>
  public virtual method Put(x: string): int => 1;
  public virtual method Put(x: T): int => 2;
end B;
public class D: B<int>
  public override method Put(x: int): int => 3;
end D;
public class E<Q>: B<Q>
  public override method Put(x: string): int => 4;
end E;
public class U public static method N<T>(e: T): int where T: IC<int> => e.Put(7); public static method M<T>(e: T): int where T: IC<string> => e.Put("s"); end U;
public class Program
  public static method Main(): int
    using var d := new D(); using var e := new E<int>(); var i: IC<int> := d; var s: IC<string> := d; var i2: IC<int> := e; var s2: IC<string> := e; Console.WriteLine($"{i.Put(1)} {s.Put("a")} {i2.Put(1)} {s2.Put("a")} {U.N<D>(d)} {U.M<D>(d)} {U.N<E<int>>(e)} {U.M<E<int>>(e)}");
    return 0;
  end Main;
end Program;
