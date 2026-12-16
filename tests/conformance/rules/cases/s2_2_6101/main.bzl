//! case: s2_2_6101
//! doc: spec
//! section: 2.2
//! title: a pattern head naming an import alias resolves
//! rule: thereafter `Tx.Ledger` names that module's public `Ledger`
//! cites: 2.2, 2.7, 19.3
//! expect: run
//! stdout: 2
//! notes: Control for #10668 (alias-qualified pattern head).
module App;
import Lib as L;
public class Program
  public static method Main()
    var c := L.U.MkC();
    var n := 0;
    case c of
      L.Col.Green => n := 2
    end case;
    Console.WriteLine(n);
  end Main;
end Program;
