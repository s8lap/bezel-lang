//! case: s28_9_9609
//! doc: spec
//! section: 28.9
//! title: a function value read with Peek stays callable after the Stack<Object> is cleared
//! rule: the type's lifetime is managed by the runtime without user involvement. ... `Clear()`,
//!   `Remove`, and `RemoveAt` remove without disposing
//! cites: 28.9, 28.11
//! expect: run
//! stdout: 2
//! notes: Harvested from rev-m100 (probe stack_object_fn_peek_survives_clear). Function values are
//!   runtime-managed (28.9); a collection slot holding one is a shared-reference slot
//!   (28.11).
module Conf;
// trace: Push stores f in an Object slot; p borrows it by Peek; Clear removes without disposing;
//   the runtime-managed closure stays callable: 2.
import System;
import System.Collections;

public class Program
  public static method Main()
    using var st: Stack<Object> := new Stack<Object>();
    do
      var f: () -> int := lambda() => 2;
      st.Push(f);
    end;
    var p := st.Peek();
    st.Clear();
    Console.WriteLine((p as () -> int)!());
  end Main;
end Program;
