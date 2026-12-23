//! case: s12_1_9976
//! doc: spec
//! section: 12.1
//! title: abstract Array<T> overloads split over two subclass levels each reach their own override
//! rule: An `override` matches exactly one virtual member
//! cites: 12.5, 14.1
//! expect: run
//! stdout: 123
//! notes: rv-10932 probes/p07_gen_nested
module Conf;
import System;
import System.Collections;
import System.Collections.Generic;
public abstract class A<T>
  public abstract method F(x: Array<T>): int;
  public abstract method F(x: Array<Array<T>>): int;
  public abstract method F(x: T): int;
  public method U(a: Array<T>, b: Array<Array<T>>, c: T): int => this.F(a) * 100 + this.F(b) * 10 + this.F(c);
end A;
public abstract class B<Q>: A<Q>
  public override method F(x: Array<Array<Q>>): int => 2;
end B;
public class C: B<int>
  public override method F(x: int): int => 3;
  public override method F(x: Array<int>): int => 1;
end C;
public class Program
  public static method Main(): int
    using var c := new C(); var a: Array<int> := [1]; using var b := new Array<Array<int>>(0); Console.WriteLine($"{c.U(a, b, 1)}");
    return 0;
  end Main;
end Program;
