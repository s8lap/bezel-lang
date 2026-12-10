//! case: s9_4_9503
//! doc: spec
//! section: 9.4
//! title: a generic record's element store into its own [N]T field is
//!   rejected
//! rule: or an inline-array-field chain `this._arr[i] := e`
//! cites: 9.4, 15.1, 14.1
//! expect: reject
//! diagnostic: `this` binds a borrow of the receiver value
//! issue: 8088
//! notes: Harvested from the rev-m68 (rev68_generic_record_reject) review
//!   (corpus-candidates).
module Conf;
// trace: `this._cells[i] := v` in Grid<T>.Mark is the inline-array-field chain `this._arr[i] := e` the rule
//   names, a store into the receiver's own storage in a record method body: rejected, the type parameter
//   making no difference.
public record Grid<T>
  private _cells: [3]T;
  public constructor(x: T) _cells := [x, x, x]; end constructor;
  public method Mark(i: int, v: T)
    this._cells[i] := v;
  end Mark;
end Grid;
public class Program
  public static method Main()
    var g := new Grid<int>(0);
    g.Mark(1, 2);
  end Main;
end Program;
