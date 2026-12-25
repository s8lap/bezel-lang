//! case: s5_1_6601
//! doc: spec
//! section: 5.1
//! title: a compile-time constant whose value is in range converts to the parameter's integer type
//! rule: An expression of integer type that is a compile-time constant
//!   ([§17.14](#sec-constant-expressions)) implicitly converts to
//!   any integer type whose range contains its value
//! cites: 5.1, 17.14, 6.7
//! expect: run
//! stdout: compiled
module Conf;
// trace: K is a compile-time constant of value 200, inside int's range, so it converts to the int parameter of Delay and the program prints compiled.
import System.Threading.Tasks;

public class Program
  public static method Main()
    const K: long := 200L;
    var t := Task.Delay(K);
    Console.WriteLine("compiled");
  end Main;
end Program;
