using System;
using System.Drawing;
using System.Windows.Forms;

namespace VcrFactory {
    internal sealed class ProjectListView : ListView {
        ListViewItem rangeAnchor;

        public void ClearRangeAnchor() {
            rangeAnchor=null;
        }

        protected override void WndProc(ref Message message) {
            const int LeftButtonDown=0x0201;
            if(message.Msg==LeftButtonDown) {
                long coordinates=message.LParam.ToInt64();
                var point=new Point(unchecked((short)coordinates),unchecked((short)(coordinates>>16)));
                if(ClientRectangle.Contains(point)) {
                    var hit=HitTest(point);
                    bool shift=(ModifierKeys&Keys.Shift)!=0;
                    bool checkbox=(hit.Location&ListViewHitTestLocations.StateImage)!=0;
                    ListViewItem item=hit.Item??FindRow(point.Y);
                    if(item!=null && (shift || !checkbox)) {
                        Focus();
                        SelectProject(item,shift,(ModifierKeys&Keys.Control)!=0);
                        return;
                    }
                    if(checkbox && item!=null)rangeAnchor=item;
                }
            }
            base.WndProc(ref message);
        }

        ListViewItem FindRow(int y) {
            foreach(ListViewItem row in Items) {
                Rectangle bounds=row.Bounds;
                if(bounds.Top<=y && y<bounds.Bottom)return row;
            }
            return null;
        }

        protected override void OnKeyDown(KeyEventArgs e) {
            if(e.Shift && FocusedItem!=null && (e.KeyCode==Keys.Up || e.KeyCode==Keys.Down)) {
                int next=FocusedItem.Index+(e.KeyCode==Keys.Up?-1:1);
                if(next>=0 && next<Items.Count)SelectProject(Items[next],true,e.Control);
                e.SuppressKeyPress=true;
            }
            base.OnKeyDown(e);
        }

        internal void SelectProject(ListViewItem item,bool range,bool extend) {
            if(rangeAnchor==null || rangeAnchor.ListView!=this)rangeAnchor=FocusedItem??item;
            BeginUpdate();
            try {
                if(range) {
                    int first=Math.Min(rangeAnchor.Index,item.Index);
                    int last=Math.Max(rangeAnchor.Index,item.Index);
                    foreach(ListViewItem row in Items) {
                        if(row.Index>=first && row.Index<=last)row.Selected=true;
                        else if(!extend)row.Selected=false;
                    }
                } else {
                    if(!extend)SelectedIndices.Clear();
                    item.Selected=!extend || !item.Selected;
                    rangeAnchor=item;
                }
                item.Focused=true;
                item.EnsureVisible();
            } finally {
                EndUpdate();
            }
        }
    }
}
