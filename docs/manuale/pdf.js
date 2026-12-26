const {chromium}=require('playwright');const [,,src,out,foot]=process.argv;
(async()=>{const b=await chromium.launch();const p=await b.newPage();await p.goto('file://'+src,{waitUntil:'load'});await p.evaluate(()=>document.fonts.ready);
await p.pdf({path:out,preferCSSPageSize:true,printBackground:true,displayHeaderFooter:true,headerTemplate:'<i></i>',footerTemplate:foot,outline:true,tagged:true});await b.close()})()
