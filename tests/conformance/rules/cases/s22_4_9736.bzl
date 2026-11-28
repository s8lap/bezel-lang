//! case: s22_4_9736
//! doc: spec
//! section: 22.4
//! title: a `not TryPop` return guard in a do block leaves the recipient readable, disposed at the block's end
//! rule: The variable's scope is the enclosing block, from the call onward. It is in scope in both
//!   branches of any surrounding `if` and after the call.
//! cites: 22.4, 28.3.10
//! expect: run
//! output: 7
//!   dtor 7
//!   after-do
//! notes: Harvested from the #9798 review (r43-rev-c230ff-9750, probe N18_if_in_do_block_trace).
//!   The enclosing block of the recipient is the do block.
module Conf;

public class Tr
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
  destructor Console.WriteLine("dtor " + this.v.ToString()); end destructor;
end Tr;

public class Program
  public static method Main(): int
    using var st := new OwningStack<Tr>();
    st.Push(new Tr(7));
    do
      if not st.TryPop(out var b) then return 1; end;
      Console.WriteLine(b!.v);
    end;
    Console.WriteLine("after-do");
    return 0;
  end Main;
end Program;
