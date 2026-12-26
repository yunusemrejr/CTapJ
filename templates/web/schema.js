// The data model, shared with the server. Generated from the collections in CTapJ.
window.SCHEMA = {
@@for c in collections
  "@@{c.name}": {
    label: "@@{c.label|json}", parent: "@@{c.parent}", read: "@@{c.read}", create: "@@{c.create}",
    children: [
@@for k in c.children
      "@@{k.name}",
@@end
    ],
    fields: [
@@for f in c.fields
      { name: "@@{f.name}", label: "@@{f.label|json}", type: "@@{f.type}", required: @@{?f.required:true}@@{?!f.required:false} },
@@end
    ],
  },
@@end
};
