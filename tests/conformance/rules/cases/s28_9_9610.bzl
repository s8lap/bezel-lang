//! case: s28_9_9610
//! doc: spec
//! section: 28.9
//! title: a function value popped from a Stack<Object> stays callable after the stack is disposed
//! rule: the type's lifetime is managed by the runtime without user involvement.
//! cites: 28.9, 28.11
//! expect: run
//! stdout: 2
//! notes: Harvested from rev-m100 (probe stack_object_fn_reader_outlives_container). Function
//!   values are runtime-managed (28.9); a collection slot holding one is a shared-reference
//!   slot (28.11).
module Conf;
// trace: Pop transfers the slot's reference to o; the stack is disposed at the end of the inner
//   do-block but the closure is runtime-managed (no disposal obligation), so o() is 2 after it.
import System;
import System.Collections;

public class Program
  public static method Main()
    var o: Object := "";
    do
      using var st: Stack<Object> := new Stack<Object>();
      do
        var f: () -> int := lambda() => 2;
        st.Push(f);
      end;
      o := st.Pop();
    end;
    Console.WriteLine((o as () -> int)!());
  end Main;
end Program;
