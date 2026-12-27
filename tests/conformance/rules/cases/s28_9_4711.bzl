//! case: s28_9_4711
//! doc: spec
//! section: 28.9
//! title: an override whose block getter binds the interface property read to a local and returns it is a lend
//! rule: a getter never transfers a reclamation obligation to its reader
//! cites: 28.9, 28.6, 23.3
//! expect: run
//! stdout: s=1200
//! issue: 6447
module Conf;

public class Cursor: IEnumerator<int>
  private cur: int := 0;
  private hi: int;

  public constructor(hi: int)
    this.hi := hi;
  end constructor;

  public method MoveNext(): bool
    cur := cur + 1;
    return cur <= hi;
  end MoveNext;

  public property Current: int get => cur;
  end Current;
end Cursor;

public class Numbers: IEnumerable<int>
  private hi: int;

  public constructor(hi: int)
    this.hi := hi;
  end constructor;

  public method GetEnumerator(): IEnumerator<int> => new Cursor(hi);
end Numbers;

public interface ISrc
  readonly property P: Numbers;
end ISrc;

public class Src: ISrc
  private owned _p: Numbers := new Numbers(3);

  public constructor()
  end constructor;

  public property P: Numbers get => _p;
  end P;
end Src;

public class HBase
  protected owned _f: Numbers;

  public constructor()
    _f := new Numbers(3);
  end constructor;

  public virtual property Seq: Numbers get => do
    var t := _f;
    return t;
  end;
  end Seq;
end HBase;

public class Holder: HBase
  private owned _s: ISrc := new Src();

  public constructor()
    base();
  end constructor;

  public override property Seq: Numbers get => do
    var t := _s.P;
    return t;
  end;
  end Seq;
end Holder;

public class Program
  public static method Main()
    var s := 0;
    for var i in 0..<200 do
      var h: HBase := new Holder();
      for var x in h.Seq do
        s := s + x;
      end;
    end for;
    Console.WriteLine($"s={s}");
  end Main;
end Program;
